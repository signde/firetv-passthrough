// Runs src/gazelle-usb-direct.js against a model of Fire OS's USB driver: out_write opens the DAC for a stream in
// standby, out_standby gives it back, and opening a stream reads the DAC's abilities, which waits while it is in use
// (adev_open_output_stream, adev_close_output_stream, out_write and out_standby in audio.usb.default.so).
const assert = require('node:assert/strict');
const vm = require('node:vm');
const fs = require('node:fs');
const source = fs.readFileSync(require('node:path').join(__dirname, '../src/gazelle-usb-direct.js'), 'utf8');
const OPEN = 0x1159, CLOSE = 0x14d5, STANDBY = 0x1cf5, PROXY_OPEN = 0x200d, SET_VOLUME = 0x1eb5, WRITE = 0x1ebd;
const HASHES = {
  [0xfc0 + ':' + 0x1a24]: '69af55d26baefb15a6bd8055cad2bf453b55775c22eed654a71940a03cf5f6ca',
  [0x13a0 + ':' + 0x16e0]: 'f37f9af06894a00f3e6f9df600b082d7c8bab07da2abeba17a19c56b1a6c21fe'
};
// tinyalsa's formats: as Android's number, and the bytes of a sample.
const PCM = [1, 3, null, 4, 6], BYTES = [2, 4, 1, 4, 3];
const GET_FORMAT = 0x1cb1, CONFIG = 0x800000, MIXER = 0, DIRECT = 1, HI_RES = 0x1001, HANG = 'waits forever';

function fixture({guarded = true, changed = null, volume = false, broken = false, table = {},
  config = [44100, 224, 2, 0], asked = config[0], works = [], format = 3, formats = [1], refuses = [],
  hooked = true, damaged = false, settling = 0} = {}) {
  const usb = 0x100000, alsa = 0x200000, device = 0x300000, list = device + 0x15c, playback = 0x400000, capture = 0x400100;
  const memory = new Map(), attached = new Map(), events = [], hooks = [], locked = new Set();
  // Work of other threads: runs at the next call that lets them run, and again and again if it returns true.
  let others = [], enabled = true, now = 1900, next = 0x500000, dac = null, failing = false, pins = 0, noVolume = 0;
  let silent = 0, sleeps = 0, lost = false, waits = 0;
  const badLocks = [], badUnlocks = []; // of the script's coming calls, which fail
  const scans = [], tried = [], ramps = []; // the rates tried, the format and bytes of a frame at that, and the rate a stream had when it got its volume
  const parked = []; // the streams the script put in standby
  const scaled = new Map(); // the streams src/usb-volume.c has: channels, whether as a line output
  const get = address => memory.get(address) ?? 0;
  const P = value => ({value, add: n => P(value + n), sub: n => P(value - n), equals: p => p.value === value,
    toString: () => '0x' + value.toString(16), toUInt32: () => value >>> 0, toInt32: () => value | 0,
    readPointer: () => {
      assert(memory.has(value), 'a pointer read from freed or unknown memory');
      assert(value !== list || locked.has(device + 0x9c), 'the list is read with the lock held');
      return P(get(value));
    },
    writePointer: p => memory.set(value, p.value), readU32: () => get(value) >>> 0, writeS32: n => memory.set(value, n),
    writeU32: n => { assert(Number.isInteger(n)); memory.set(value, n); }, isNull: () => value === 0,
    readU8: () => { assert(memory.has(value), 'a stream read after it was freed'); return get(value); },
    readByteArray: size => (value - (value < alsa ? usb : alsa)) + ':' + size});
  function letOthersRun() {
    const work = others;
    others = [];
    for (const job of work) if (job()) others.push(job);
  }
  const lock = address => {
    if (locked.has(address)) throw new Error(HANG);
    locked.add(address);
  };
  const unlock = address => assert(locked.delete(address), 'only a lock that is held is given back');
  function call(offset, args, original) {
    const callbacks = attached.get(offset), state = {};
    callbacks?.onEnter?.call(state, args);
    const status = original(args);
    let result = status;
    callbacks?.onLeave?.call(state, Object.assign(P(status), {replace: p => { result = p.value; }}));
    return result;
  }
  // ---- the driver
  function standby(stream) {
    lock(stream + 0x78);
    if (!get(stream + 0x80)) {
      lock(device + 0x9c);
      if (dac === stream) dac = null;
      unlock(device + 0x9c);
      memory.set(stream + 0x80, 1);
    }
    unlock(stream + 0x78);
    return 0;
  }
  const proxyOpen = proxy => call(PROXY_OPEN, [P(proxy)], args => {
    const profile = get(args[0].value);
    if (get(profile) < 0) return -22;
    if (get(profile + 8)) return 0;
    if (dac !== null) return -12;
    dac = args[0].value - 0x90;
    return 0;
  });
  // Whether the audio reached the DAC.
  function write(stream) {
    lock(stream + 0x78);
    let ok = true;
    if (get(stream + 0x80)) {
      lock(device + 0x9c);
      ok = proxyOpen(stream + 0x90) === 0;
      if (lost) lost = false; else unlock(device + 0x9c);
      if (ok) memory.set(stream + 0x80, 0);
    }
    assert(!ok || dac === stream, 'only the stream that has the DAC writes to it');
    unlock(stream + 0x78);
    return ok;
  }
  function open(flags) {
    const result = next + 0xf00;
    let stream = 0;
    memory.set(CONFIG, asked);
    memory.set(CONFIG + 8, format);
    const status = call(OPEN, [P(device), P(1), P(0x4000000), P(flags), P(CONFIG), P(result), P(0)], () => {
      letOthersRun();
      lock(device + 0x9c);
      if (dac !== null) throw new Error(HANG);
      if (flags & HI_RES && now < 1900 + settling) throw new Error(HANG);
      if (get(CONFIG) === 0) memory.set(CONFIG, config[0]); // the driver takes the first rate of the DAC
      unlock(device + 0x9c);
      if (failing) return -22;
      stream = next;
      next += 0x1000;
      const node = stream + 0xd8, last = get(list + 4);
      // A format the DAC lacks becomes its default one, and Android is told so.
      let pcm = PCM.indexOf(format);
      if (!formats.includes(pcm)) memory.set(CONFIG + 8, PCM[pcm = formats[0]]);
      for (const [offset, value] of [[0x78, 0], [0x80, 1], [0x84, device], [0x90, playback], [0xd8, list], [0xdc, last],
        [0x10, usb + (table.get_format || GET_FORMAT)], [0x94, 2], [0xa4, pcm], [0xc0, 2 * BYTES[pcm]], [0x3c, usb + (table.set_volume || SET_VOLUME)], [0x40, usb + (table.write || WRITE)], [0xd0, 2],
        [0x98, config[0]], [0x9c, config[1]], [0xa0, config[2]], [0xbc, config[3]]])
        memory.set(stream + offset, value);
      if (damaged) memory.delete(stream + 0xbc);
      memory.set(last, node);
      memory.set(list + 4, node);
      memory.set(result, stream);
      return 0;
    });
    assert.equal(get(result), status ? 0 : stream);
    return status ? null : stream;
  }
  function unlink(stream) {
    lock(device + 0x9c);
    memory.set(get(stream + 0xdc), get(stream + 0xd8));
    memory.set(get(stream + 0xd8) + 4, get(stream + 0xdc));
    unlock(device + 0x9c);
  }
  function closeOutput(stream) {
    letOthersRun();
    unlink(stream);
    standby(stream);
    assert(!scaled.has(stream), 'the volume code has let go of the stream before it is freed');
    for (const offset of [0x10, 0x94, 0xa4, 0xc0, 0x78, 0x80, 0x84, 0x90, 0xd8, 0xdc, 0x3c, 0x40, 0xd0, 0x98, 0x9c, 0xa0, 0xbc])
      memory.delete(stream + offset);
    return 0;
  }
  const close = stream => call(CLOSE, [P(device), P(stream)], () => closeOutput(stream));
  memory.set(list, list);
  memory.set(list + 4, list);
  memory.set(capture + 8, 0x10000000);
  memory.set(playback, 1);
  const natives = {
    pthread_mutex_lock: p => {
      letOthersRun();
      if (badLocks.shift()) return 22;
      lock(p.value);
      return 0;
    },
    pthread_mutex_unlock: p => {
      if (badUnlocks.shift()) return 1;
      unlock(p.value);
      letOthersRun();
      return 0;
    },
    clock_gettime: (id, p) => {
      assert.equal(id, 1); // CLOCK_MONOTONIC
      memory.set(p.value, Math.floor(now / 1000));
      memory.set(p.value + 4, now % 1000 * 1000000 + 999999);
      return 0;
    },
    // The script's own call of the driver's close, with its hook called for that or not.
    [CLOSE]: (dev, stream) => { assert.equal(dev.value, device); hooked ? close(stream.value) : closeOutput(stream.value); },
    // As proxy_scan_rates in libalsautils.so: opens the DAC with each rate, up to the first that works.
    scan: (proxy, rates) => {
      letOthersRun();
      assert.equal(dac, null, 'nobody has the DAC while its rates are tried');
      assert(!get(proxy.value + 0x2c));
      scans.push(get(rates.value));
      tried.push([get(proxy.value + 0x14), get(proxy.value + 0x30)]);
      if (refuses.includes(get(proxy.value + 0x14))) return -22;
      for (let at = rates.value, i = 0; get(at); at += 4, i++) {
        assert(at < rates.value + 8, 'the list has an end');
        if (works.includes(get(at))) return i;
      }
      return -22;
    },
    takes: (profile, pcm) => { assert.equal(profile.value, playback); return formats.includes(pcm) ? 1 : 0; },
    usleep: us => {
      if (us === 500000) { waits++; now += 500; assert.equal(locked.size, 0); letOthersRun(); return 0; }
      assert.equal(us, 1000); assert(others.length, HANG); sleeps++; letOthersRun(); return 0;
    },
    [STANDBY]: p => { parked.push(p.value); letOthersRun(); return standby(p.value); }
  };
  const context = {
    ptr: P,
    Memory: {alloc: size => {
      for (let at = 0; at < 16; at += 4) memory.set(0x990000 + at, 12345); // not cleared
      return P({4096: 0x980000, 8: 0x990000, 16: 0x9a0000}[size] || 0x900000);
    }},
    USB_VOLUME_SOURCE: 'the volume code', Script: {pin: () => { pins++; }, unpin: () => { pins--; }},
    CModule: function (code, symbols) {
      assert.equal(code, 'the volume code');
      assert.equal(symbols.usb_volumes.value, 0x980000);
      this.usb_volume_check = () => broken ? 5 : 0;
      this.usb_volume_open = (stream, channels, line, narrow) => {
        if (noVolume) return noVolume;
        scaled.set(stream.value, [channels, line, narrow]);
        ramps.push(get(stream.value + 0x98));
        return 0;
      };
      this.usb_volume_close = stream => { assert(scaled.delete(stream.value)); return stream.value === silent ? 1 : 0; };
    },
    Process: {getModuleByName: name => ({
      base: P(name === 'audio.usb.default.so' ? usb : alsa),
      getExportByName: symbol => name === 'libc.so' ? symbol : symbol === 'proxy_scan_rates' ? 'scan' :
        symbol === 'profile_is_format_valid' ? 'takes' :
        (assert.equal(symbol, 'proxy_open'), P(alsa + PROXY_OPEN))
    })},
    NativeFunction: function (target) {
      return typeof target === 'function' ? target : natives[typeof target === 'string' ? target : target.value - usb];
    },
    Checksum: {compute: (_, range) => range === changed ? 'changed' : HASHES[range]},
    Interceptor: {attach: (p, callbacks) => {
      const offset = p.value - (p.value < alsa ? usb : alsa);
      attached.set(offset, callbacks);
      return {detach: () => attached.delete(offset)};
    }}
  };
  vm.createContext(context);
  vm.runInContext(source, context);
  if (guarded) context.guardGazelleUsbDirect(hooks, () => enabled, (kind, data) => events.push({kind, ...data}), volume);
  return {open, close, unlink, write, standby, hooks, attached, events,
    openMicrophone: () => { memory.set(0x700090, capture); return proxyOpen(0x700090) === 0; },
    meanwhile: job => others.push(job), dac: () => dac, locked: () => locked.size,
    // Whether another thread could write to the stream now, without waiting.
    periods: stream => get(stream + 0xa0),
    rate: stream => get(stream + 0x98), told: () => get(CONFIG), scans, ramps, tried, toldFormat: () => get(CONFIG + 8),
    sample: stream => [get(stream + 0xa4), get(stream + 0xc0)],
    free: stream => !locked.has(stream + 0x78) && !locked.has(device + 0x9c),
    ask: rate => { asked = rate; }, waits: () => waits,
    sleeps: () => sleeps, failLocks: (...calls) => badLocks.push(...calls), failUnlocks: (...calls) => badUnlocks.push(...calls),
    parked: stream => parked.filter(each => each === stream).length,
    loseLock: () => { lost = true; },
    listed: () => { const all = []; for (let n = get(list); n !== list; n = get(n)) all.push(n - 0xd8); return all; },
    wait: ms => { now += ms; }, disable: () => { enabled = false; },
    scaled, pins: () => pins, refuseVolume: code => { noVolume = code; }, silence: stream => { silent = stream; },
    fail: value => { failing = value; }, kinds: () => events.map(event => event.kind)};
}

// The Cube 3 as it is, once it has a direct output: a hi-res track right after a sound hangs its audio service.
{
  const t = fixture({guarded: false}), mixer = t.open(MIXER);
  assert(t.write(mixer));
  assert.throws(() => t.open(HI_RES), {message: HANG});
}
// And a track opened while the DAC was free loses its audio while the mixer has it.
{
  const t = fixture({guarded: false}), mixer = t.open(MIXER), track = t.open(HI_RES);
  assert(t.write(mixer));
  assert(!t.write(track));
}

// With the guard: the track opens, and its first write reaches the DAC. The mixer waits while it plays.
{
  const t = fixture(), mixer = t.open(MIXER);
  assert.deepEqual(t.kinds(), ['usb-direct-guard-installed']);
  assert.equal(t.hooks.length, 3);
  for (let i = 0; i < 5; i++) assert(t.write(mixer));
  const track = t.open(HI_RES);
  assert.equal(t.dac(), null);
  assert(!t.write(mixer), 'the mixer does not take the DAC back before the track starts');
  assert(t.write(track));
  for (let i = 0; i < 100; i++) assert(!t.write(mixer) && t.write(track));
  t.standby(mixer);
  assert(t.write(track));
  // Paused: sounds play again. Played on: from its first write.
  t.standby(track);
  assert(t.write(mixer));
  assert(t.write(track));
  assert.equal(t.dac(), track);
  t.close(track);
  assert(t.write(mixer), 'after the track the mixer has the DAC again');
  assert.equal(t.locked(), 0);
  assert.deepEqual(t.events.filter(event => event.kind === 'usb-dac-freed').map(event => event.reason), ['open', 'start']);
  assert.deepEqual(t.events.filter(event => event.kind === 'usb-dac-refused').map(event => event.count), [1, 2, 4, 8, 16, 32, 64]);
}

// A track that opens and doesn't start holds the DAC back for a moment only; its start still works after that.
{
  const t = fixture(), mixer = t.open(MIXER), track = t.open(DIRECT);
  assert(!t.write(mixer));
  t.wait(499);
  assert(!t.write(mixer));
  t.wait(1);
  assert(t.write(mixer));
  assert(t.write(track));
  // Closed without having started: nothing is held back.
  t.close(track);
  const unused = t.open(DIRECT);
  assert(!t.write(mixer));
  t.close(unused);
  assert(t.write(mixer));
}

// The mixer writes at the worst moments: while a stream opens and while a track takes the DAC.
{
  const t = fixture(), mixer = t.open(MIXER);
  assert(t.write(mixer));
  let tries = 0;
  const sound = () => { if (t.free(mixer)) { tries++; t.write(mixer); } return true; };
  t.meanwhile(sound);
  const track = t.open(HI_RES);
  for (let i = 0; i < 20; i++) {
    t.wait(1000);
    t.standby(track);
    t.write(mixer);
    assert(t.write(track));
    assert.equal(t.dac(), track);
  }
  assert(tries > 60, 'the mixer tried at each step');
}

// The mixer's output opens again while a track plays (the DAC was plugged in again): no hang, and the track goes on.
{
  const t = fixture(), track = t.open(HI_RES);
  assert(t.write(track));
  const mixer = t.open(MIXER);
  assert.equal(t.dac(), null);
  assert(t.write(track) && !t.write(mixer));
}

// A second track, while the first one is being closed: that one is off the driver's list but still has the DAC, and
// gives it up on its own thread. The second track waits for that.
{
  const t = fixture(), first = t.open(HI_RES), close = t.attached.get(CLOSE), state = {};
  assert(t.write(first));
  close.onEnter.call(state, [null, {value: first, toString: () => '0x' + first.toString(16)}]);
  t.unlink(first);
  let step = 0;
  t.meanwhile(() => {
    if (++step < 10) return true;
    t.standby(first);
    close.onLeave.call(state);
    return false;
  });
  const second = t.open(HI_RES);
  assert.equal(step, 10);
  assert(t.write(second));
}

// The same when the first track's close begins while the lock is taken to look for streams.
{
  const t = fixture(), first = t.open(HI_RES), close = t.attached.get(CLOSE), state = {};
  assert(t.write(first));
  let step = 0;
  t.meanwhile(() => {
    if (++step === 1) {
      close.onEnter.call(state, [null, {value: first, toString: () => '0x' + first.toString(16)}]);
      t.unlink(first);
    }
    if (step < 10) return true;
    t.standby(first);
    close.onLeave.call(state);
    return false;
  });
  const second = t.open(HI_RES);
  assert.equal(step, 10);
  assert(t.write(second));
  assert(!t.kinds().includes('usb-wait-ended'));
}

// Closing a stream waits until its standby from here is done, so the driver never frees it meanwhile.
{
  const t = fixture(), mixer = t.open(MIXER), close = t.attached.get(CLOSE), key = '0x' + mixer.toString(16);
  assert(t.write(mixer));
  let step = 0;
  t.meanwhile(() => {
    // The device lock is taken, then given back: from there on the mixer's stream is marked.
    if (++step < 2) return true;
    assert.throws(() => close.onEnter.call({}, [null, {value: mixer, toString: () => key}]), {message: HANG});
    close.onLeave.call({key});
    return false;
  });
  t.open(HI_RES);
  assert.equal(step, 2);
}

// A track that is closed at the moment it starts: it doesn't wait for its own close or put itself in standby.
{
  const t = fixture(), track = t.open(HI_RES), close = t.attached.get(CLOSE);
  let begun = false;
  t.meanwhile(() => {
    close.onEnter.call({}, [null, {value: track, toString: () => '0x' + track.toString(16)}]);
    begun = true;
    return false;
  });
  assert(t.write(track));
  assert(begun && !t.kinds().includes('usb-dac-standby-failed'));
}

// A DAC that was just plugged in and hangs when the direct output asks it at once what it can do. The question is the
// opening with no rate. It waits half a second, and the mixer has the DAC meanwhile.
{
  const t = fixture({guarded: false, asked: 0, settling: 400});
  t.open(MIXER);
  assert.throws(() => t.open(HI_RES), {message: HANG});
}
{
  const t = fixture({asked: 0, settling: 400}), mixer = t.open(MIXER);
  assert.equal(t.waits(), 0, "the mixer's output asks as Fire OS does");
  let played = false;
  t.meanwhile(() => { played = t.write(mixer); });
  const asked = t.open(HI_RES);
  assert(asked && played);
  assert.equal(t.waits(), 1);
  assert(t.kinds().includes('usb-dac-freed'));
  t.close(asked);
  // Android opens it again with a rate it was told, and so does every track: no wait.
  t.ask(44100);
  const track = t.open(HI_RES);
  assert(t.write(track));
  assert.equal(t.waits(), 1);
}
// The runtime ends during the wait, or was off before: nothing is done to the stream.
{
  const t = fixture({asked: 0}), mixer = t.open(MIXER);
  t.meanwhile(() => { t.disable(); });
  assert(t.open(HI_RES));
  assert.equal(t.parked(mixer), 0);
  assert(t.open(HI_RES));
  assert.equal(t.waits(), 1);
}

// Not touched: a USB microphone, a failed opening, and everything while the runtime is off.
{
  const t = fixture(), mixer = t.open(MIXER), track = t.open(HI_RES);
  assert(t.write(track));
  assert(t.openMicrophone());
  t.fail(true);
  t.standby(track);
  assert.equal(t.open(HI_RES), null);
  assert(t.write(mixer), 'a track that failed to open holds nothing back');
  t.fail(false);
  t.disable();
  assert(!t.write(track), 'as Fire OS does by itself');
  assert.throws(() => t.open(HI_RES), {message: HANG});
}

// Any order of sounds, tracks, pauses and closes, with the mixer writing in between: a track never loses audio, and
// nothing hangs, is used after it was freed or stays locked.
for (let seed = 1; seed <= 300; seed++) {
  let state = seed;
  const random = n => (state = (state * 48271) % 0x7fffffff) % n;
  const t = fixture({volume: seed % 2 === 0, hooked: seed % 3 !== 0}), mixer = t.open(MIXER), tracks = [];
  t.meanwhile(() => { if (t.free(mixer) && random(2)) random(3) ? t.write(mixer) : t.standby(mixer); return true; });
  for (let i = 0; i < 60; i++) {
    const track = tracks[0];
    switch (random(6)) {
      case 0: case 1: t.write(mixer); break;
      case 2: t.standby(mixer); break;
      case 3:
        if (track) { t.standby(track); break; }
        t.refuseVolume(random(4) ? 0 : 1);
        const opened = t.open(HI_RES);
        if (opened !== null) tracks.push(opened);
        break;
      case 4: if (track && !random(3)) t.close(tracks.pop()); else t.wait(random(700)); break;
      default: if (track) assert(t.write(track));
    }
    assert.equal(t.locked(), 0);
    assert.deepEqual(t.listed(), [mixer, ...tracks]);
    assert.deepEqual([t.pins(), t.scaled.size], [tracks.length, tracks.length]);
  }
  for (const kind of ['usb-dac-standby-failed', 'usb-wait-ended', 'usb-lock-failed']) assert(!t.kinds().includes(kind));
}

// A direct stream keeps 100 ms ahead of the DAC instead of 10, set before the DAC is opened for it. The mixer's streams
// keep what they have, and so does a stream that isn't as expected.
for (const [config, periods] of [[[44100, 224, 2, 0], 20], [[48000, 240, 2, 0], 20], [[96000, 480, 2, 0], 20],
  [[192000, 960, 2, 0], 20], [[44100, 448, 2, 0], 10], [[44100, 224, 4, 0], 4], [[44100, 0, 2, 0], 2], [[0, 224, 2, 0], 2],
  [[44100, 224, 2, 0x700000], 2]]) {
  const t = fixture({config}), mixer = t.open(MIXER), track = t.open(HI_RES);
  assert.equal(t.periods(mixer), config[2]);
  assert.equal(t.periods(track), periods);
  assert.equal(t.kinds().includes('usb-buffer-unchanged'), periods === config[2]);
  assert(t.write(track));
}

// Fire OS's driver limits everything above 96 kHz to that. A direct stream gets its own rate back if the DAC opens with
// it, before its volume and its buffer are set up for that rate. The mixer's streams keep the driver's.
for (const [asked, frames] of [[176400, 896], [192000, 960]]) {
  const t = fixture({config: [96000, frames, 2, 0], asked, works: [asked]}), mixer = t.open(MIXER);
  assert(t.write(mixer));
  assert.equal(t.rate(mixer), 96000);
  assert.equal(t.scans.length, 0);
  // The mixer tries to play all the time, also while the rate is tried.
  t.meanwhile(() => { if (t.free(mixer)) t.write(mixer); return true; });
  const track = t.open(HI_RES);
  assert.deepEqual(t.scans, [asked]);
  assert.equal(t.rate(track), asked);
  assert.equal(t.told(), asked);
  assert.deepEqual(t.ramps, [asked]);
  assert.equal(t.periods(track), 20);
  assert.deepEqual(t.events.filter(event => event.kind.startsWith('usb-stream')), [{kind: 'usb-stream-fitted', rate: asked, limited: 96000, format: 3}]);
  assert.deepEqual([...t.scaled], [[track, [2, 1, 0]]]);
  assert(t.write(track));
}
// Also a track in another format than 32-bit, which stays as it is.
{
  const t = fixture({config: [96000, 960, 2, 0], asked: 192000, works: [192000], format: 6, formats: [1, 4]}), track = t.open(HI_RES);
  assert.deepEqual([t.rate(track), t.told(), t.toldFormat()], [192000, 192000, 6]);
  assert.deepEqual([...t.scaled], [[track, [2, 1, 0]]]);
}
// The DAC doesn't open with it: Android is told the rate the stream has, closes it, and the mixer plays the track.
{
  const t = fixture({config: [96000, 960, 2, 0], asked: 192000}), mixer = t.open(MIXER), track = t.open(HI_RES);
  assert.equal(t.rate(track), 96000);
  assert.equal(t.told(), 96000);
  assert(t.kinds().includes('usb-stream-refused') && !t.kinds().includes('usb-stream-fitted'));
  t.close(track);
  assert(t.write(mixer));
}
// A stream with its own rate is left alone.
{
  const t = fixture({config: [96000, 480, 2, 0]}), track = t.open(HI_RES);
  assert.equal(t.scans.length, 0);
  assert.equal(t.rate(track), 96000);
  assert(!t.kinds().some(kind => kind.startsWith('usb-stream')));
}

// A DAC without 32-bit samples: a 32-bit track opens in the best format it has, at its own rate. Android keeps writing
// 32-bit, and the driver counts frames of the DAC's size.
for (const [formats, best, bytes] of [[[0], 0, 4], [[0, 4], 4, 6], [[4], 4, 6], [[0, 3], 3, 8], [[0, 3, 4], 4, 6]]) {
  for (const [config, asked] of [[[44100, 224, 2, 0], 44100], [[96000, 960, 2, 0], 192000]]) {
    const t = fixture({config, asked, works: [asked], formats}), mixer = t.open(MIXER);
    assert(t.write(mixer));
    const mixed = t.sample(mixer), track = t.open(HI_RES);
    assert.deepEqual(t.scans, [asked]);
    assert.deepEqual(t.tried, [[best, bytes]]);
    assert.deepEqual(t.sample(track), [best, bytes]);
    assert.deepEqual([t.rate(track), t.told(), t.toldFormat()], [asked, asked, 3]);
    assert.deepEqual([...t.scaled], [[track, [2, 1, 1]]]);
    assert.equal(t.periods(track), 20);
    assert.deepEqual(t.sample(mixer), mixed);
    assert(t.write(track));
  }
}
// It doesn't open with that format after all: Android sees that it isn't 32-bit.
for (const options of [{formats: [0], works: [44100], refuses: [0]}, {formats: [0, 4], works: [44100], refuses: [4]}]) {
  const t = fixture(options), before = PCM[options.formats[0]], track = t.open(HI_RES);
  assert.equal(t.toldFormat(), before);
  assert.equal(t.told(), 44100);
  assert.deepEqual(t.sample(track), [options.formats[0], 2 * BYTES[options.formats[0]]]);
  assert.deepEqual([...t.scaled], [[track, [2, 1, 0]]]);
}
// A track in another format the DAC lacks: the same. In one it has: as it is, also next to 32-bit.
for (const [format, formats, told] of [[6, [1], 3], [4, [0], 1], [1, [1, 0], 1], [6, [1, 4], 6], [3, [0, 1, 4], 3]]) {
  const t = fixture({format, formats, works: [44100]}), track = t.open(HI_RES);
  assert.equal(t.toldFormat(), told);
  assert.equal(t.scans.length, 0);
  assert.deepEqual([...t.scaled], [[track, [2, 1, 0]]]);
}

// Volume control: direct streams get it before they play, with their channels, and only those. The script stays loaded
// while a stream uses its code.
{
  const t = fixture({volume: true}), mixer = t.open(MIXER);
  assert.deepEqual(t.events, [{kind: 'usb-direct-guard-installed', volume: true}]);
  assert.equal(t.scaled.size + t.pins(), 0);
  const track = t.open(HI_RES);
  assert.deepEqual([...t.scaled], [[track, [2, 0, 0]]]);
  assert.equal(t.pins(), 1);
  assert(t.write(track));
  t.close(mixer);
  assert.equal(t.scaled.size, 1);
  t.close(track);
  assert.equal(t.scaled.size + t.pins(), 0);
  assert(!t.kinds().some(kind => kind.startsWith('usb-volume')));
  // Android sent no volume: it was silent, and that is logged.
  const quiet = t.open(HI_RES);
  t.silence(quiet);
  t.close(quiet);
  assert.equal(t.kinds().at(-1), 'usb-volume-missing');
  t.fail(true);
  assert.equal(t.open(HI_RES), null);
  assert.equal(t.scaled.size + t.pins(), 0);
}

// Volume control off: as a line output.
{
  const t = fixture(), track = t.open(HI_RES);
  assert.equal(t.events[0].volume, false);
  assert.deepEqual([...t.scaled], [[track, [2, 1, 0]]]);
  t.close(track);
  assert.equal(t.scaled.size + t.pins(), 0);
}

// A stream that can't get its volume is refused, so it never plays at full scale; the track then goes to the mixer. So
// is one that can't be read. Android never hears of the stream, so the driver closes it from here.
for (const hooked of [true, false]) {
  for (const options of [{volume: true}, {volume: true, table: {write: WRITE + 2}}, {volume: true, table: {set_volume: WRITE}},
    {volume: true, table: {get_format: WRITE}}, {volume: true, damaged: true}]) {
    const t = fixture({...options, hooked}), mixer = t.open(MIXER);
    if (!options.table && !options.damaged) t.refuseVolume(1);
    assert(t.write(mixer));
    assert.equal(t.open(HI_RES), null);
    assert.equal(t.events.at(-1).kind, options.damaged ? 'usb-stream-failed' : 'usb-volume-failed');
    assert.deepEqual([t.pins(), t.scaled.size, t.locked()], [0, 0, 0]);
    assert.deepEqual(t.listed(), [mixer]);
    assert(t.write(mixer), 'and holds nothing back');
  }
}

// Another thread's direct stream starts while a refused one is closed. It never touches a stream that is freed.
for (const hooked of [true, false]) {
  const t = fixture({hooked}), track = t.open(HI_RES);
  let starts = 0;
  t.meanwhile(() => {
    if (!t.free(track)) return true;
    t.standby(track);
    t.write(track);
    starts++;
    return true;
  });
  t.refuseVolume(1);
  for (let i = 0; i < 5; i++) assert.equal(t.open(HI_RES), null);
  assert(starts > 5);
  assert.deepEqual(t.listed(), [track]);
  assert(!t.kinds().includes('usb-dac-standby-failed'));
}

// The device's lock fails. The list of streams is then left alone, no lock is given back that isn't held or taken twice,
// and the driver opens the DAC only with it.
{
  const t = fixture(), mixer = t.open(MIXER);
  t.failLocks(true);
  const track = t.open(HI_RES);
  assert.notEqual(track, null);
  assert.deepEqual(t.events.at(-1), {kind: 'usb-lock-failed', error: 22, count: 1});
  t.failUnlocks(true);
  assert(t.write(track), 'as Fire OS starts it by itself');
  assert.equal(t.locked(), 0);
  t.standby(track);
  t.failLocks(false, true); // the second is the one before the driver goes on
  t.loseLock();
  assert(!t.write(track));
  assert.deepEqual([t.dac(), t.locked()], [null, 0]);
  assert(t.write(track), 'the next write starts it');
  assert(!t.write(mixer));
  assert.equal(t.events.filter(event => event.kind === 'usb-lock-failed').length, 2, 'the 3rd is not logged');
}

// A close that never ends: after a second a stream opens without waiting for it, and leaves that one alone.
{
  const t = fixture(), stuck = t.open(HI_RES), mixer = t.open(MIXER);
  t.attached.get(CLOSE).onEnter.call({}, [null, {value: stuck, toString: () => '0x' + stuck.toString(16)}]);
  t.meanwhile(() => true);
  assert(t.write(mixer));
  const before = t.parked(stuck), track = t.open(HI_RES);
  assert.equal(t.sleeps(), 1000);
  assert.deepEqual(t.events.filter(event => event.kind === 'usb-wait-ended'), [{kind: 'usb-wait-ended', reason: 'close', count: 1}]);
  assert.equal(t.parked(stuck), before);
  assert(t.write(track));
}

// A standby that never ends: after a second the close of another stream goes on without it, and that stream is not used
// any more.
{
  const t = fixture(), mixer = t.open(MIXER), track = t.open(HI_RES);
  const before = t.parked(mixer);
  let begun = false;
  t.meanwhile(() => true);
  t.meanwhile(() => {
    if (t.parked(mixer) === before) return true; // both streams are marked by then
    begun = true;
    t.close(track);
    return false;
  });
  assert.notEqual(t.open(HI_RES), null);
  assert(begun);
  assert.equal(t.sleeps(), 1000);
  assert.deepEqual(t.events.filter(event => event.kind === 'usb-wait-ended'), [{kind: 'usb-wait-ended', reason: 'standby', count: 1}]);
  assert(!t.kinds().includes('usb-dac-standby-failed'));
}

// The volume code doesn't work as built on this Cube: nothing is installed, so direct output stays off.
{
  const t = fixture({volume: true, broken: true});
  assert.deepEqual(t.events, [{kind: 'usb-direct-guard-skipped', reason: 'Error: Volume check 5'}]);
  assert.equal(t.hooks.length + t.attached.size, 0);
}

// Another driver build: nothing is installed.
for (const changed of Object.keys(HASHES)) {
  const t = fixture({changed});
  assert.deepEqual(t.kinds(), ['usb-direct-guard-skipped']);
  assert.equal(t.hooks.length + t.attached.size, 0);
}
console.log('PASS: a hi-res track right after a sound opens and loses nothing, the mixer waits meanwhile, a DAC just plugged in, closes, refused tracks, failing locks, endless waits, microphone, buffer, rate, formats, volume control, code checks');
