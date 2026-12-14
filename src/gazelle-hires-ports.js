// Gazelle hi-res renderer port lifetime. While a direct PCM stream plays through
// Fire OS's hi-res renderer, Android's mixer output joins it through a second
// port and its writer waits in port_push for a free slot. Closing another
// stream (and set_low_latency) calls hires_chk_stop on the mixer from that
// thread, which frees the port under the waiting writer: it never wakes, and
// every mixer track stays silent until the audio HAL restarts. Skip a stop while
// that stream is inside hires_chk_render. Its next write unregisters the port on
// its own thread once the hi-res path no longer applies, and a closing stream,
// which no longer writes, still stops its own port.
const GAZELLE_HIRES_PORT_CODE_HASH = '05579767fd39881e74803df945e3d95253fae5508824dd5cd02d1cc5485c07d2';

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
    pending.push(Interceptor.attach(render, {
      onEnter(args) {
        this.stream = args[0].toString();
        writing.set(this.stream, (writing.get(this.stream) || 0) + 1);
      },
      onLeave() {
        const count = writing.get(this.stream) - 1;
        if (count > 0) writing.set(this.stream, count); else writing.delete(this.stream);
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
