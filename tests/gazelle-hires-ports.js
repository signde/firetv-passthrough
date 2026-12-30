// Runs src/gazelle-hires-ports.js against a model of Fire OS's hi-res renderer queue: port_open makes room for two
// periods, a period being the first write, port_push takes a slot per write and tries until all of it is in, and
// playing gives a slot back per whole period (with port_pop_with_config, all in the audio HAL).
const assert = require('node:assert/strict');
const vm = require('node:vm');
const fs = require('node:fs');
const source = fs.readFileSync(require('node:path').join(__dirname, '../src/gazelle-hires-ports.js'), 'utf8');
const RENDER = 0x3f465, STOP = 0x3f65d, OPEN = 0x3dff5, FRAME_SIZE = 0x3e105, PORT_CODE = 0x3f464, PUSH_CODE = 0x3dff4, TASK_CODE = 0x3ea78;
const HASHES = {
  [PORT_CODE + ':' + 0x21c]: '05579767fd39881e74803df945e3d95253fae5508824dd5cd02d1cc5485c07d2',
  [PUSH_CODE + ':' + 0x718]: '5f4ff849ee385a5c5b5329b25a8c55fd6183048b9dffb900eae319b2473002a6',
  [TASK_CODE + ':' + 0x5e8]: '434566cce25300c1d0c347fef66e87d637bcb536244b43402ba31ce5f3b569f0'
};
const FRAME = 8, PERIOD = 1536 * FRAME;

function fixture({guarded = true, changed = null, chunk = 384 * FRAME, frame = FRAME, opened = true, openAt = OPEN} = {}) {
  const base = 0x100000, stream = 0x500000, adev = 0x600000, renderer = 0x700000, port = 0x800000,
    config = 0x400000;
  const memory = new Map(), attached = new Map(), hooks = [], events = [];
  let enabled = true, locked = false, slots = 2, pushed = 0, played = 0, posts = 0, failing = '', spins = 0;
  const P = value => ({value, isNull: () => value === 0, add: n => P(value + n), sub: p => P(value - p.value),
    equals: p => value === p.value, toString: () => '0x' + value.toString(16), toUInt32: () => value >>> 0,
    readPointer: () => P(memory.get(value) ?? 0), writePointer: p => memory.set(value, p.value),
    readU32: () => { assert(value >= 0x1000, 'read through a null pointer'); return memory.get(value) ?? 0; },
    readByteArray: size => (value - base) + ':' + size,
    readU64: () => ({toNumber: () => memory.get(value) ?? 0}),
    writeU64: n => { assert(locked, 'the count of played bytes changes only with the renderer locked'); memory.set(value, n); }});
  const hal = {base: P(base), getExportByName: name =>
    P(base + {hires_chk_render: RENDER, hires_chk_stop: STOP, port_open: openAt}[name])};
  const libc = {
    pthread_mutex_lock: p => {
      assert.equal(p.value, renderer + 0x24);
      assert(!locked);
      if (failing === 'pthread_mutex_lock') return 22;
      locked = true;
      return 0;
    },
    pthread_mutex_unlock: p => {
      assert.equal(p.value, renderer + 0x24);
      assert(locked, 'only a mutex that was locked is unlocked');
      locked = false;
      return 0;
    },
    sem_post: p => {
      assert.equal(p.value, port + 0x38);
      if (failing === 'sem_post') return -1;
      slots++;
      posts++;
      return 0;
    }
  };
  const frameSize = p => { assert.equal(p.value, config); return frame; };
  const context = {NULL: P(0), ptr: P, Memory: {alloc: () => P(0x900000)}, Process: {getModuleByName: name => {
    assert.equal(name, 'libc.so');
    return {getExportByName: symbol => symbol};
  }}, NativeFunction: function (target) { return target.value === base + FRAME_SIZE ? frameSize : libc[target]; },
  Checksum: {compute: (_, range) => range === changed ? 'changed' : HASHES[range]},
  Interceptor: {attach: (p, callbacks) => {
    attached.set(p.value - base, callbacks);
    return {detach: () => attached.delete(p.value - base)};
  }}};
  vm.createContext(context);
  vm.runInContext(source, context);
  if (guarded) context.guardGazelleHiresPorts(hal, hooks, () => enabled, (kind, data) => events.push({kind, ...data}));
  memory.set(stream + 0x128, adev);
  memory.set(adev + 0x110b4, renderer);
  if (opened) open(1536 * frame);
  const period = () => memory.get(port + 0x48);

  // port_open, called by hires_chk_render for a stream without a port, with the size of its first write.
  function open(size) {
    const args = [P(config), P(size), P(2), P(0xb00000), P(stream)];
    attached.get(OPEN)?.onEnter.call({}, args);
    memory.set(port + 0x48, args[1].value);
    memory.set(stream + 0x468, port);
  }

  // hr_task: plays one chunk if the queue has it. The HAL's own code, so without the lock check.
  function play() {
    if (pushed - played < chunk) return false;
    const before = memory.get(port + 0x40) ?? 0, after = before + chunk;
    memory.set(port + 0x40, after);
    played += chunk;
    slots += Math.floor(after / period()) - Math.floor(before / period());
    return true;
  }
  // hires_chk_render: false if port_push would never return, for want of a slot or of room.
  function write(size, during = () => {}) {
    const state = {}, callbacks = attached.get(RENDER);
    callbacks?.onEnter.call(state, [P(stream), P(0), P(0xa00000), P(size)]);
    during();
    if (memory.get(stream + 0x468) === undefined) open(size);
    while (slots === 0) if (!play()) return false;
    slots--;
    if (size <= period()) assert(2 * period() - (pushed - played) >= size, 'a write that may go on has room in the queue');
    for (let left = size; ;) {
      const part = Math.min(left, 2 * period() - (pushed - played));
      pushed += part;
      left -= part;
      if (left === 0) break;
      spins++;
      if (!play()) return false;
    }
    callbacks?.onLeave.call(state, P(0));
    assert(!locked);
    return true;
  }
  function stop(target = stream) {
    const args = [P(target)];
    attached.get(STOP).onEnter.call({returnAddress: P(base + 0x1234)}, args);
    return args[0].value;
  }
  // The output goes to standby: its next write opens a new port.
  function standby() {
    memory.delete(stream + 0x468);
    memory.delete(port + 0x40);
    slots = 2;
    pushed = played = 0;
  }
  return {write, play, stop, standby, events, hooks, stream, closePort: () => memory.set(stream + 0x468, 0),
    disable: () => { enabled = false; }, fail: name => { failing = name; }, slots: () => slots, posts: () => posts,
    spins: () => spins, period: () => period() / frame, raised: () => events.filter(e => e.kind === 'hires-port-period-raised'),
    counted: () => memory.get(port + 0x40) ?? 0, played: () => played / FRAME, kinds: () => events.map(e => e.kind),
    logged: () => events.filter(e => e.kind === 'hires-port-slot-returned').map(e => e.count)};
}

// A Cube 3 whose hi-res output hung had 112 writes done with 169364 frames, 169344 of them played (it plays 384 at a
// time), and write 113 waiting. Which writes were short is not known; these sizes give the same counts.
const trial = [...Array(60).fill(1536), 300, ...Array(50).fill(1536), 104];
function run(t, sizes) {
  for (let i = 0; i < sizes.length; i++) if (!t.write(sizes[i] * FRAME)) return i + 1;
  return 0;
}
{
  assert.equal(trial.length, 112);
  assert.equal(trial.reduce((a, b) => a + b), 169364);
  const hung = fixture({guarded: false});
  assert.equal(run(hung, [...trial, 1536]), 113, 'the queue as it is in the HAL waits forever');
  assert.equal(hung.played(), 169344);
  const t = fixture();
  assert.equal(run(t, [...trial, ...Array(200).fill(1536)]), 0);
  assert.deepEqual(t.kinds().filter(kind => kind !== 'hires-port-slot-returned'), ['hires-port-guard-installed']);
}

// One short write costs nothing yet. A track that runs dry again and again (as tried on a Cube 3 with the fix) hangs
// the queue without it as soon as its short writes lack more than a period.
for (const size of [0, 1, 100, 383, 404, 760, 1000, 1535]) {
  const once = [...Array(20).fill(1536), size, ...Array(150).fill(1536)];
  assert.equal(run(fixture({guarded: false}), once), 0);
  assert.equal(run(fixture(), once), 0);
  const pieces = Array(size === 1535 ? 2000 : 9).fill([...Array(20).fill(1536), size, 1536, 1536]).flat();
  assert(run(fixture({guarded: false}), pieces) > 0);
  assert.equal(run(fixture(), pieces), 0);
}

// A port opened by a short first write. Kodi's was 78 frames: without the fix its second write never returned.
const PERIOD_RAISED = 'hires-port-period-raised', INSTALLED = 'hires-port-guard-installed';
{
  const hung = fixture({guarded: false, opened: false});
  assert.equal(run(hung, [78, 1536]), 2, 'the queue as it is in the HAL takes the second write forever');
  assert.equal(hung.played(), 0);
  assert.equal(hung.slots(), 0);
  const t = fixture({opened: false});
  assert.equal(run(t, [78, ...Array(400).fill(1536)]), 0);
  assert.deepEqual(t.raised(), [{kind: PERIOD_RAISED, size: 78 * FRAME, period: PERIOD, count: 1}]);
}
for (let first = 1; first <= 1536; first++) {
  const sizes = [first, ...Array(12).fill(1536)];
  const plain = fixture({guarded: false, opened: false}), stuck = run(plain, sizes);
  assert.equal(stuck, first < 192 ? 2 : 0);
  assert.equal(plain.spins() > 0, first < 1536, 'without the fix, the writer does not wait but tries again and again');
  const t = fixture({opened: false});
  assert.equal(run(t, sizes), 0);
  assert.equal(t.spins(), 0);
  assert.equal(t.period(), 1536);
  assert.equal(t.raised().length, first < 1536 ? 1 : 0);
}

// 16-bit stereo, float stereo and float 7.1 have the same period in frames. Unknown formats are left alone.
for (const frame of [4, 8, 32]) {
  const t = fixture({opened: false, frame, chunk: 384 * frame});
  for (const frames of [100, ...Array(100).fill(1536)]) assert(t.write(frames * frame));
  assert.equal(t.period(), 1536);
  assert.equal(t.spins(), 0);
}
{
  const t = fixture({opened: false, frame: 0});
  assert(t.write(624));
  assert.deepEqual(t.kinds(), [INSTALLED]);
}

// Any mix of writes after any first one, on one output after another. Few log lines.
{
  let seed = 7;
  const random = n => (seed = (seed * 48271) % 0x7fffffff) % n, t = fixture({opened: false});
  for (let round = 0; round < 600; round++) {
    assert(t.write((1 + random(1535)) * FRAME));
    for (let i = 0; i < 60; i++) {
      for (let n = random(8); n > 0; n--) t.play();
      assert(t.write((random(4) ? 1536 : random(1537)) * FRAME));
      assert(t.slots() <= 2);
    }
    t.standby();
  }
  assert.equal(t.spins(), 0);
  assert.deepEqual(t.raised().map(e => e.count), [1, 2, 4, 8, 16, 32, 64, 128, 256, 512]);
}

// The runtime is closing, or port_open is somewhere else: the port opens as in the HAL, and later short writes are
// still counted in the second case.
{
  const t = fixture({opened: false});
  t.disable();
  assert(t.write(300 * FRAME));
  assert.equal(t.period(), 300);
  const moved = fixture({openAt: OPEN + 2});
  assert.deepEqual(moved.kinds(), ['hires-port-period-skipped', INSTALLED]);
  assert.equal(run(moved, [...trial, ...Array(200).fill(1536)]), 0);
}

// Full writes: nothing changes.
{
  const t = fixture(), plain = fixture({guarded: false});
  for (let i = 0; i < 500; i++) {
    assert(t.write(PERIOD) && plain.write(PERIOD));
    assert.equal(t.slots(), plain.slots());
  }
  assert.deepEqual(t.kinds(), ['hires-port-guard-installed']);
}

// A write longer than the port's first one gives back nothing.
{
  const t = fixture();
  assert(t.write(2 * PERIOD));
  assert.equal(t.slots(), 1);
  assert.deepEqual(t.kinds(), ['hires-port-guard-installed']);
  assert.equal(t.counted(), 0);
}

// Any mix of writes, with the renderer at any point: never stuck, never more room than there is (checked in write).
{
  let seed = 1, hung = 0;
  const random = n => (seed = (seed * 48271) % 0x7fffffff) % n;
  for (let round = 0; round < 400; round++) {
    const chunk = [64, 256, 441, 480, 1024, 1536][random(6)] * FRAME, sizes = [], plays = [];
    for (let i = 0; i < 300; i++) { sizes.push(random(4) ? 1536 : random(1537)); plays.push(random(8)); }
    for (const guarded of [true, false]) {
      const t = fixture({guarded, chunk});
      const stuck = sizes.some((size, i) => {
        for (let n = 0; n < plays[i]; n++) t.play();
        return !t.write(size * FRAME);
      });
      if (guarded) assert(!stuck); else hung += stuck;
      assert(t.slots() <= 2);
    }
  }
  assert.equal(hung, 400, 'the same writes hang the queue without the fix');
}

// The mutex can't be locked, or the slot can't be posted: nothing is counted, returned or logged for that write. One
// such write isn't enough to hang the queue, and the next ones count again.
for (const name of ['pthread_mutex_lock', 'sem_post']) {
  const t = fixture();
  assert(t.write(300 * FRAME));
  assert.equal(t.counted(), 1236 * FRAME);
  t.fail(name);
  assert(t.write(300 * FRAME));
  assert.equal(t.counted(), 1236 * FRAME, name + ' failed, so the count stays');
  assert.equal(t.slots(), 0);
  assert.deepEqual(t.kinds(), ['hires-port-guard-installed']);
  t.fail('');
  assert.equal(run(t, [...trial, ...Array(200).fill(1536)]), 0);
  assert.equal(t.logged()[0], 1, 'a slot that was not returned is not in the count');
}

// Short writes all the time: a few lines with the count so far, not one for each slot.
{
  const t = fixture();
  assert.equal(run(t, Array(480).fill(100)), 0);
  assert(t.posts() > 256 && t.posts() < 512);
  assert.deepEqual(t.logged(), [1, 2, 4, 8, 16, 32, 64, 128, 256]);
}

// No port (the hi-res path no longer applies), or the runtime is closing: nothing is touched.
for (const prepare of [t => t.closePort(), t => t.disable()]) {
  const t = fixture();
  prepare(t);
  for (let i = 0; i < 2; i++) assert(t.write(100 * FRAME));
  assert.equal(t.slots(), 0);
}

// A stop from another thread waits for the stream's write, as before.
{
  const t = fixture();
  assert(t.write(PERIOD, () => assert.equal(t.stop(), 0x900000)));
  assert.equal(t.stop(), t.stream);
  assert.deepEqual(t.kinds(), ['hires-port-guard-installed', 'hires-port-stop-deferred']);
}

// Other queue code: only the stop guard. Other stream code: no guard.
for (const code of [PUSH_CODE + ':' + 0x718, TASK_CODE + ':' + 0x5e8]) {
  const t = fixture({changed: code});
  assert.deepEqual(t.kinds(), ['hires-port-slots-skipped', 'hires-port-guard-installed']);
  assert.equal(run(t, [...trial, 1536]), 113);
  assert.equal(t.hooks.length, 2);
}
{
  const t = fixture({changed: PORT_CODE + ':' + 0x21c});
  assert.deepEqual(t.kinds(), ['hires-port-guard-skipped']);
  assert.equal(t.hooks.length, 0);
}
console.log('PASS: short writes, first or later, no longer hang the hi-res queue, full writes unchanged, room in the queue, failed calls, few log lines, stop guard, code checks');
