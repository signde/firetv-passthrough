// Called after the Gazelle firmware hash check. Only stream open/close runs in JS.
function installDolbyIecPosition(hal, hooks, event) {
  try {
    const open = hal.getExportByName('adev_open_output_stream_new');
    const close = hal.getExportByName('adev_close_output_stream_new');
    const lib = Module.load('/vendor/lib/libfiretvav_iecpos.so');
    const attach = new NativeFunction(lib.getExportByName('iec_attach'), 'void',
      ['pointer', 'uint', 'uint', 'uint']);
    const detach = new NativeFunction(lib.getExportByName('iec_detach'), 'void', ['pointer']);
    const active = new NativeFunction(lib.getExportByName('iec_active'), 'uint', []);
    hooks.push(Interceptor.attach(close, {onEnter(args) { detach(args[1]); }}));
    hooks.push(Interceptor.attach(open, {
      onEnter(args) {
        const config = args[4];
        if (config.isNull() || config.add(8).readU32() !== 0x0d000000) return;
        this.flags = args[3].toUInt32();
        this.rate = config.readU32();
        this.mask = config.add(4).readU32();
        this.output = args[5];
      },
      onLeave(ret) {
        if (this.output && !this.output.isNull() && ret.toInt32() === 0)
          attach(this.output.readPointer(), this.flags, this.rate, this.mask);
      }
    }));
    event('dolby-iec-position-ready');
    return active;
  } catch (error) {
    event('dolby-iec-position-unavailable', {message: String(error)});
    return () => 0;
  }
}
