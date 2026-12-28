// Gazelle USB DAC hand-over. Fire OS plays everything to a USB DAC through
// Android's mixer. With a direct output added to its USB audio policy, a hi-res
// track gets the DAC to itself at the track's own rate, but Fire OS's USB driver
// can't pass the DAC from the mixer to that track:
//
// - Opening a stream reads the DAC's abilities with the device lock held, and
//   that open (pcm_params_get) waits until nobody else has the DAC. The mixer
//   lets go of it about 3 s after its last sound, but needs the same lock to do
//   so. Both wait forever, and after 5 s Android ends its audio service.
// - A stream that finds the DAC taken when it starts drops its audio without an
//   error, so the start of the track is lost until the mixer lets go.
//
// So put the other outputs in standby, with the driver's own out_standby and
// without the device lock, before a stream opens and before a direct stream
// starts, and refuse the DAC to the mixer until the direct stream has it and for
// as long as it plays. A refused mixer waits as if it played, as Fire OS does by
// itself when the DAC is taken. A direct stream that pauses goes in standby, and
// the mixer can have the DAC again. A USB microphone isn't touched.
//
// It also keeps only two periods of 5 ms ahead of the DAC. The mixer's thread is a real-time one, but the thread that
// writes a direct stream isn't, and now and then it is late: the DAC runs dry, a short dropout. So a direct stream gets
// GAZELLE_USB_BUFFER instead. The driver works out its latency and position from the same numbers, so both stay right.
//
// It limits a stream to the highest rate that works, and takes the first one it finds for that. But its list begins with
// 96 and 88.2 kHz, so 176.4 and 192 kHz become 96 kHz. Android isn't told, and the track fails to play. So a direct
// stream gets its own rate back if the DAC opens with it.
//
// A DAC may have no 32-bit samples, or only 16-bit ones when it is connected in USB 1.1 mode. The Zygisk companion's
// tracks, and many hi-res ones, are 32-bit, so scripts/usb-direct.sh offers Android that format for every
// DAC. A 32-bit stream then opens in the best format the DAC has, and src/usb-volume.c makes its samples fit.
//
// When a DAC is plugged in, Android opens each output for it to ask what it can do, and the driver tries all of the DAC's
// rates at each opening, less than 1 ms apart. Fire OS alone does that twice for its mixer. With the direct output
// come more, and an E-MU 0404 USB, set up only 30 ms earlier, stopped answering in the third round, which ends Android's
// audio service. After 100 ms of quiet it took any number. So the direct output waits before it asks.
//
// The driver has no volume for a direct stream either. With volume control on, src/usb-volume.c applies the one
// Android sends (gazelleUsbVolume below). With it off, direct streams play at full scale, as a line output does, but
// for those an app or Android has muted.
const GAZELLE_USB_CODE = [
  ['audio.usb.default.so', 0xfc0, 0x1a24, '69af55d26baefb15a6bd8055cad2bf453b55775c22eed654a71940a03cf5f6ca'],
  ['libalsautils.so', 0x13a0, 0x16e0, 'f37f9af06894a00f3e6f9df600b082d7c8bab07da2abeba17a19c56b1a6c21fe']
];
// From opening a direct stream to its first write, the mixer doesn't get the DAC for this long (ms).
const GAZELLE_USB_START = 500;
// How long a DAC that was just plugged in is left alone before the direct output asks what it can do (ms).
const GAZELLE_USB_SETTLE = 500;
// What a direct stream keeps ahead of the DAC (ms).
const GAZELLE_USB_BUFFER = 100;
// Waits for another thread are over in a few ms. After this many of 1 ms something is wrong. Going on is better then:
// Android ends its audio service when a call takes 5 s.
const GAZELLE_USB_WAIT = 1000;

// Throws if the volume code doesn't work here: direct USB output then stays off, rather than playing at full scale.
function gazelleUsbVolume(usb, event, control) {
  const memory = Memory.alloc(4096);
  const code = new CModule(USB_VOLUME_SOURCE, {usb_volumes:memory});
  globalThis.__firetvUsbVolume = [code, memory]; // kept as long as the script
  const failed = new NativeFunction(code.usb_volume_check, 'int', [])();
  if (failed !== 0) throw new Error('Volume check ' + failed);
  const open = new NativeFunction(code.usb_volume_open, 'int', ['pointer', 'uint', 'uint', 'uint']);
  const close = new NativeFunction(code.usb_volume_close, 'int', ['pointer']);
  const streams = new Set();
  return {
    // Returns whether the stream has its volume. Its channel count is at +0xd0. narrow: it gets 32-bit samples from
    // Android, and the DAC those of the stream's own format.
    opened(stream, narrow) {
      let failed = 'function table';
      if ([[0x10, 0x1cb1], [0x3c, 0x1eb5], [0x40, 0x1ebd]].every(([at, code]) => stream.add(at).readPointer().equals(usb.add(code))))
        failed = open(stream, stream.add(0xd0).readU32(), control ? 0 : 1, narrow ? 1 : 0);
      if (failed !== 0) {
        event('usb-volume-failed', {reason:String(failed)});
        return false;
      }
      // The stream calls into this script's code until it closes.
      Script.pin();
      streams.add(stream.toString());
      return true;
    },
    closed(stream) {
      if (!streams.delete(stream.toString())) return;
      if (close(stream) !== 0) event('usb-volume-missing');
      Script.unpin();
    }
  };
}

// Sample formats, best first: Android's number, tinyalsa's, bytes. 24-bit packed, 24-bit in the lower part of 32, 16-bit.
const GAZELLE_USB_FORMATS = [[6, 4, 3], [4, 3, 4], [1, 0, 2]];

// A direct stream has opened, but not the DAC for it yet. config is what Android asked for, changed by the driver where
// the DAC doesn't have it: the rate, and at +8 the format, which was `format`. Told another rate or format than it asked
// for, Android closes the stream and plays the track through the mixer. The stream's proxy at +0x90 starts with the DAC's
// profile, and has the channels at +4, the rate at +8, the format at +0x14 and the bytes of a frame at +0x30.
// Returns whether the stream is to get 32-bit samples that the DAC doesn't take.
function fitGazelleUsbStream(stream, config, format, dac, event) {
  const proxy = stream.add(0x90), rate = config.readU32(), limited = proxy.add(8).readU32();
  const best = format === 3 && config.add(8).readU32() !== 3 &&
    GAZELLE_USB_FORMATS.find(([, pcm]) => dac.takes(proxy.readPointer(), pcm));
  if (limited === rate && !best) return false;
  const before = [0x14, 0x30].map(offset => proxy.add(offset).readU32());
  if (best) {
    proxy.add(0x14).writeU32(best[1]);
    proxy.add(0x30).writeU32(best[2] * proxy.add(4).readU32());
  }
  const works = dac.opensWith(proxy, rate);
  if (works) {
    proxy.add(8).writeU32(rate);
    if (best) config.add(8).writeU32(3);
  } else {
    config.writeU32(limited);
    [0x14, 0x30].forEach((offset, i) => proxy.add(offset).writeU32(before[i]));
  }
  event(works ? 'usb-stream-fitted' : 'usb-stream-refused', {rate, limited, format:best ? best[0] : format});
  return works && Boolean(best);
}

// Its proxy at +0x90 has the rate at +8, the frames of a period
// at +0xc, how many periods at +0x10, and the DAC once it is open at +0x2c.
function deepenGazelleUsb(stream, event) {
  const proxy = stream.add(0x90);
  const [rate, frames, periods] = [8, 0xc, 0x10].map(offset => proxy.add(offset).readU32());
  if (periods !== 2 || frames === 0 || rate / frames < 50 || !proxy.add(0x2c).readPointer().isNull()) {
    event('usb-buffer-unchanged', {rate, frames, periods});
    return;
  }
  proxy.add(0x10).writeU32(Math.max(periods, Math.ceil(rate * GAZELLE_USB_BUFFER / 1000 / frames)));
}

function guardGazelleUsbDirect(hooks, enabled, event, volumeControl) {
  const pending = [];
  try {
    for (const [name, offset, size, hash] of GAZELLE_USB_CODE) {
      if (Checksum.compute('sha256', Process.getModuleByName(name).base.add(offset).readByteArray(size)) !== hash)
        throw new Error('Unreviewed USB audio code: ' + name);
    }
    const usb = Process.getModuleByName('audio.usb.default.so').base;
    const thumb = offset => usb.add(offset + 1);
    const volume = gazelleUsbVolume(usb, event, volumeControl);
    const libc = Process.getModuleByName('libc.so');
    const [lock, unlock] = ['pthread_mutex_lock', 'pthread_mutex_unlock'].map(name =>
      new NativeFunction(libc.getExportByName(name), 'int', ['pointer']));
    const usleep = new NativeFunction(libc.getExportByName('usleep'), 'int', ['uint']);
    const standby = new NativeFunction(thumb(0x1cf4), 'int', ['pointer']);
    const closeStream = new NativeFunction(thumb(0x14d4), 'void', ['pointer', 'pointer']);
    // CLOCK_MONOTONIC in ms: the time of day jumps when the Cube gets it from the network. No other thread runs
    // JavaScript during this call, so they can share its memory.
    const clock = new NativeFunction(libc.getExportByName('clock_gettime'), 'int', ['int', 'pointer'], {scheduling:'exclusive'});
    const time = Memory.alloc(16);
    const now = () => {
      clock(1, time);
      return time.readU32() * 1000 + Math.floor(time.add(4).readU32() / 1000000);
    };
    const alsa = Process.getModuleByName('libalsautils.so');
    // proxy_scan_rates(proxy, rates): the place of the first rate the DAC opens with, in a list that ends with 0.
    const scanRates = new NativeFunction(alsa.getExportByName('proxy_scan_rates'), 'int', ['pointer', 'pointer']);
    const hasFormat = new NativeFunction(alsa.getExportByName('profile_is_format_valid'), 'int', ['pointer', 'int']);
    const dac = {
      takes: (profile, format) => (hasFormat(profile, format) & 0xff) !== 0,
      opensWith(proxy, rate) {
        const rates = Memory.alloc(8);
        rates.writeU32(rate);
        rates.add(4).writeU32(0);
        return scanRates(proxy, rates) === 0;
      }
    };
    // The device: its lock at +0x9c, its output streams at +0x15c. A stream: in standby at +0x80, the device at
    // +0x84, its proxy at +0x90, its place in that list at +0xd8. A proxy starts with its profile: card, device, direction.
    const deviceLock = device => device.add(0x9c);
    const isStandby = stream => stream.add(0x80).readU8() !== 0;
    // proxy_open returns -EINVAL for a profile without a card, before it touches anything.
    const refused = Memory.alloc(0x50), noCard = refused.add(0x40);
    refused.writePointer(noCard);
    noCard.writeS32(-1);
    noCard.add(4).writeS32(-1);

    const direct = new Map();                       // direct streams
    const closing = new Set(), parking = new Map(); // streams being closed, and marked for standby
    let opening = 0, claiming = 0, reservedUntil = 0;
    // What can happen at each write is logged the 1st, 2nd, 4th, 8th time and so on.
    const counts = new Map();
    function seldom(kind, data) {
      const count = (counts.get(kind) || 0) + 1;
      counts.set(kind, count);
      if ((count & (count - 1)) === 0) event(kind, {...data, count});
    }
    // call: lock or unlock. Returns whether it worked.
    function deviceLocking(call, device) {
      const error = call(deviceLock(device));
      if (error !== 0) seldom('usb-lock-failed', {error});
      return error === 0;
    }

    // With the device lock held.
    function outputs(device) {
      const head = device.add(0x15c), streams = [];
      for (let node = head.readPointer(); !node.equals(head); node = node.readPointer()) streams.push(node.sub(0xd8));
      return streams;
    }
    // JavaScript runs on one thread at a time, but others get their turn during a native call. So the streams to put in
    // standby are marked while the device lock keeps them in the list: closing a marked stream waits until its standby
    // is done. One that is being closed may still have the DAC, and gives it up on its own thread: wait for that first.
    // If that takes too long, go on without it: it may be freed at any time. Without the lock the list can't be read, and
    // no stream is marked.
    // self: the direct stream that starts, whose own close may be waiting for it. Without the device lock.
    function mark(device, self) {
      const othersClosing = () => closing.size > (self && closing.has(self) ? 1 : 0);
      for (let waited = 0;;) {
        for (; othersClosing() && waited < GAZELLE_USB_WAIT; waited++) usleep(1000);
        if (!deviceLocking(lock, device)) return [];
        try {
          if (othersClosing()) {
            if (waited < GAZELLE_USB_WAIT) continue;
            seldom('usb-wait-ended', {reason:'close'});
          }
          // A direct stream that starts leaves the other direct ones, and holds its own lock.
          const streams = outputs(device).filter(stream => !closing.has(stream.toString()) &&
            (!self || (stream.toString() !== self && !direct.has(stream.toString()))));
          for (const stream of streams) parking.set(stream.toString(), (parking.get(stream.toString()) || 0) + 1);
          return streams;
        } finally {
          deviceLocking(unlock, device);
        }
      }
    }
    // Returns how many of the marked streams had the DAC open.
    function park(streams) {
      let freed = 0;
      for (const stream of streams) {
        const key = stream.toString();
        if (!parking.has(key)) continue; // its close waited too long, and it may be freed by now
        try {
          if (!isStandby(stream)) freed++;
          standby(stream);
        } catch (e) {
          event('usb-dac-standby-failed', {reason:String(e)});
        }
        const count = parking.get(key) - 1;
        if (count > 0) parking.set(key, count); else parking.delete(key);
      }
      return freed;
    }
    // Before the driver closes a stream: nothing here uses it from now on. Its key goes from closing after that.
    function letGo(stream) {
      const key = stream.toString();
      closing.add(key);
      if (direct.delete(key) && direct.size === 0) reservedUntil = 0;
      let waited = 0;
      for (; parking.has(key) && waited < GAZELLE_USB_WAIT; waited++) usleep(1000);
      if (parking.delete(key)) seldom('usb-wait-ended', {reason:'standby'});
      volume.closed(stream);
      return key;
    }
    function reserved() {
      if (claiming > 0 || now() < reservedUntil) return true;
      for (const stream of direct.values()) if (!isStandby(stream)) return true;
      return false;
    }

    // adev_open_output_stream(device, handle, devices, flags, config, stream, address)
    pending.push(Interceptor.attach(thumb(0x1158), {
      onEnter(args) {
        this.direct = (args[3].toUInt32() & 1) !== 0;
        // Android leaves the rate open only when it asks what a DAC can do. Nothing is held back meanwhile.
        if (this.direct && enabled() && args[4].readU32() === 0) usleep(GAZELLE_USB_SETTLE * 1000);
        this.active = enabled();
        if (!this.active) return;
        this.device = args[0];
        this.config = args[4];
        this.format = args[4].add(8).readU32();
        this.result = args[5];
        opening++;
        const freed = park(mark(args[0], null));
        if (freed > 0) event('usb-dac-freed', {reason:'open', direct:this.direct});
      },
      onLeave(status) {
        if (!this.active) return;
        try {
          if (!this.direct || status.toInt32() !== 0) return;
          const stream = this.result.readPointer();
          let ready = false;
          try {
            // This opens the DAC, so while the mixer can't have it.
            const narrow = fitGazelleUsbStream(stream, this.config, this.format, dac, event);
            ready = volume.opened(stream, narrow);
            if (ready) deepenGazelleUsb(stream, event);
          } catch (e) {
            ready = false;
            event('usb-stream-failed', {reason:String(e)});
          }
          if (!ready) {
            // It would play at full scale. Refused, the track goes to the mixer, at Android's volume. Android never
            // gets to know this stream, so it is closed here.
            this.result.writePointer(ptr(0));
            status.replace(ptr(-22));
            const key = letGo(stream);
            try { closeStream(this.device, stream); } finally { closing.delete(key); }
            return;
          }
          direct.set(stream.toString(), stream);
          reservedUntil = now() + GAZELLE_USB_START;
        } finally {
          opening--;
        }
      }
    }));
    // adev_close_output_stream(device, stream)
    pending.push(Interceptor.attach(thumb(0x14d4), {
      onEnter(args) {
        this.key = letGo(args[1]);
      },
      onLeave() {
        closing.delete(this.key);
      }
    }));
    // proxy_open(proxy): the driver calls it when a stream in standby gets its next write, with the locks of that
    // stream and of the device held.
    pending.push(Interceptor.attach(alsa.getExportByName('proxy_open'), {
      onEnter(args) {
        if (!enabled() || args[0].readPointer().add(8).readU32() !== 0) return; // PCM_OUT is 0
        const stream = args[0].sub(0x90), key = stream.toString();
        if (opening > 0 || (!direct.has(key) && reserved())) {
          args[0] = refused;
          seldom('usb-dac-refused'); // at each write of the mixer while a direct stream plays
          return;
        }
        if (!direct.has(key)) return;
        const device = stream.add(0x84).readPointer();
        // Without the device's lock the others can't be told to let go: the driver then starts it as it always does.
        if (!deviceLocking(unlock, device)) return;
        claiming++;
        let freed = 0, held = false;
        try {
          freed = park(mark(device, key));
        } finally {
          held = deviceLocking(lock, device);
          claiming--;
        }
        reservedUntil = 0;
        if (!held) {
          args[0] = refused; // the driver counts on the lock when it opens the DAC
          return;
        }
        if (freed > 0) event('usb-dac-freed', {reason:'start', direct:true});
      }
    }));
    hooks.push(...pending);
    event('usb-direct-guard-installed', {volume:volumeControl});
  } catch (e) {
    for (const hook of pending.reverse()) { try { hook.detach(); } catch (_) {} }
    event('usb-direct-guard-skipped', {reason:String(e)});
  }
}
