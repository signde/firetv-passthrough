// Gazelle hi-res renderer port lifetime. While a direct PCM stream plays through
// Fire OS's hi-res renderer, Android's mixer output joins it through a second
// port and its writer waits in port_push for a free slot. Closing another
// stream (and set_low_latency) calls hires_chk_stop on the mixer from that
// thread, which frees the port under the waiting writer: it never wakes, and
// every mixer track stays silent until the audio HAL restarts. Skip a stop while
// that stream is inside hires_chk_render. Its next write unregisters the port on
// its own thread once the hi-res path no longer applies, and a closing stream,
// which no longer writes, still stops its own port.
//
// The renderer also counts a port's queue in writes, not bytes. Each write takes
// one of two slots, however short it is, but a slot comes back only for each
// whole period of audio played (a period is the size of the port's first write).
// A track's last write before it runs dry is short. Once a stream's short writes
// lack more than a period in all, the queue runs dry with no slot left: the next
// write waits forever, and the hi-res output stays taken until the audio HAL
// restarts. After a short write, count what it lacks as played, and give a slot
// back if that completes a period. So a write still waits until the queue has
// room for a period, but no longer once it is dry.
//
// A port's queue holds two periods, and hr_task plays 384 frames at a time. After
// a first write below 192 frames, even a full queue never has enough to play: the
// next write goes on in port_push without a pause, forever. After a longer one it
// goes on like that until there is room. Fire OS writes 1536 frames at a time to
// these streams, so open the port with that period. A shorter first write then
// counts as a short write.
const GAZELLE_HIRES_PORT_CODE_HASH = '05579767fd39881e74803df945e3d95253fae5508824dd5cd02d1cc5485c07d2';
// port_open to port_commit, and hr_task, which plays from the ports with the renderer's mutex held.
const GAZELLE_HIRES_QUEUE_CODE = [
  [0x3dff4, 0x718, '5f4ff849ee385a5c5b5329b25a8c55fd6183048b9dffb900eae319b2473002a6'],
  [0x3ea78, 0x5e8, '434566cce25300c1d0c347fef66e87d637bcb536244b43402ba31ce5f3b569f0']
];

const GAZELLE_HIRES_PERIOD = 1536;

// An app can send short writes all the time: log 1, 2, 4, 8 and so on, with the count.
function countGazelleHires(event, kind) {
  let count = 0;
  return data => {
    count++;
    if ((count & (count - 1)) === 0) event(kind, {...data, count});
  };
}

// Returns a function to call after each hires_chk_render, on the writing thread.
function returnGazelleHiresSlots(hal, enabled, event) {
  for (const [offset, size, hash] of GAZELLE_HIRES_QUEUE_CODE) {
    if (Checksum.compute('sha256', hal.base.add(offset).readByteArray(size)) !== hash)
      throw new Error('Unreviewed hi-res queue code');
  }
  const libc = Process.getModuleByName('libc.so');
  const [lock, unlock, post] = ['pthread_mutex_lock', 'pthread_mutex_unlock', 'sem_post'].map(name =>
    new NativeFunction(libc.getExportByName(name), 'int', ['pointer']));
  const returnedSlot = countGazelleHires(event, 'hires-port-slot-returned');
  return (stream, size) => {
    const port = stream.add(0x468).readPointer();
    if (!enabled() || port.isNull()) return;
    // The port: its semaphore at +0x38, the bytes played at +0x40, its period at +0x48.
    const period = port.add(0x48).readU32();
    if (size >= period) return;
    const mutex = stream.add(0x128).readPointer().add(0x110b4).readPointer().add(0x24);
    let returned = false;
    if (lock(mutex) !== 0) return;
    try {
      const played = port.add(0x40).readU64().toNumber();
      const counted = played + period - size;
      returned = Math.floor(counted / period) > Math.floor(played / period);
      // Without the slot, the missing part doesn't count as played either.
      if (returned && post(port.add(0x38)) !== 0) return;
      port.add(0x40).writeU64(counted);
    } finally {
      unlock(mutex);
    }
    if (returned) returnedSlot({size, period});
  };
}

// Only hires_chk_render calls port_open(config, bytes of the first write, 2 slots, ...). Its code is checked with the
// queue's, and so is the function in it that returns the bytes of a frame.
function openGazelleHiresPort(hal, enabled, event) {
  const open = hal.getExportByName('port_open');
  if (!open.equals(hal.base.add(0x3dff5))) throw new Error('Unreviewed hi-res queue code');
  const frameSize = new NativeFunction(hal.base.add(0x3e105), 'uint32', ['pointer']);
  const raised = countGazelleHires(event, 'hires-port-period-raised');
  return Interceptor.attach(open, {
    onEnter(args) {
      if (!enabled()) return;
      const size = args[1].toUInt32();
      const period = GAZELLE_HIRES_PERIOD * frameSize(args[0]);
      if (size >= period) return;
      args[1] = ptr(period);
      raised({size, period});
    }
  });
}

function guardGazelleHiresPorts(hal, hooks, enabled, event) {
  const pending = [];
  try {
    const render = hal.getExportByName('hires_chk_render');
    const stop = hal.getExportByName('hires_chk_stop');
    // hires_chk_render and hires_chk_stop are adjacent; the stream keeps its port at +0x468.
    if (!render.equals(hal.base.add(0x3f465)) || !stop.equals(hal.base.add(0x3f65d)) ||
        Checksum.compute('sha256', hal.base.add(0x3f464).readByteArray(0x21c)) !== GAZELLE_HIRES_PORT_CODE_HASH)
      throw new Error('Unreviewed hi-res renderer code');
    // hires_chk_stop returns at once for a stream without a port.
    const portless = Memory.alloc(0x470);
    portless.add(0x468).writePointer(NULL);
    const writing = new Map();
    let returnSlots = null;
    try {
      returnSlots = returnGazelleHiresSlots(hal, enabled, event);
    } catch (e) {
      event('hires-port-slots-skipped', {reason:String(e)});
    }
    // The first write needs both: with a longer period it is a short write.
    if (returnSlots) {
      try {
        pending.push(openGazelleHiresPort(hal, enabled, event));
      } catch (e) {
        event('hires-port-period-skipped', {reason:String(e)});
      }
    }
    pending.push(Interceptor.attach(render, {
      onEnter(args) {
        this.pointer = args[0];
        this.size = args[3].toUInt32();
        this.stream = args[0].toString();
        writing.set(this.stream, (writing.get(this.stream) || 0) + 1);
      },
      onLeave() {
        // Still marked as writing, so no other thread frees the port meanwhile.
        try {
          if (returnSlots) returnSlots(this.pointer, this.size);
        } finally {
          const count = writing.get(this.stream) - 1;
          if (count > 0) writing.set(this.stream, count); else writing.delete(this.stream);
        }
      }
    }));
    pending.push(Interceptor.attach(stop, {
      onEnter(args) {
        if (!enabled() || !writing.has(args[0].toString()) || args[0].add(0x468).readPointer().isNull()) return;
        args[0] = portless;
        event('hires-port-stop-deferred', {caller:this.returnAddress.sub(hal.base).toString()});
      }
    }));
    hooks.push(...pending);
    event('hires-port-guard-installed');
  } catch (e) {
    for (const hook of pending.reverse()) { try { hook.detach(); } catch (_) {} }
    event('hires-port-guard-skipped', {reason:String(e)});
  }
}
