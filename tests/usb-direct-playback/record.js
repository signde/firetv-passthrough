// Test capture for a Cube where the module's direct USB output runs: what Fire OS's USB driver hands to the DAC
// (proxy_write in libalsautils.so), one file per use of the DAC. While the file usb_norate exists, a DAC that opens with
// none of the rates it is tried with (proxy_scan_rates); while usb_noformat does, one without the formats whose numbers
// are in it (profile_is_format_valid). Else reads only, and stays away from the functions the module
// hooks itself. Gone when the injector exits.
const DIR = '/data/vendor/amzn_audio/', LIMIT = 60 * 1000 * 1000;
const FORMATS = ['s16', 's32', 's8', 's24_32', 's24'];   // tinyalsa's pcm_format
const log = new File(DIR + 'usb_cap.log', 'w');
const say = text => { log.write(`${Date.now()} ${text}\n`); log.flush(); };
try {
  const lib = Process.getModuleByName('libalsautils.so'), streams = {};
  let count = 0;
  Interceptor.attach(lib.getExportByName('proxy_write'), {
    onEnter(args) {
      const p = args[0], key = p.toString(), n = args[2].toInt32();
      if (n <= 0 || n > (1 << 20)) return;
      let s = streams[key];
      if (!s) {
        s = streams[key] = { n: ++count, bytes: 0, file: new File(`${DIR}usb_cap.${count}.raw`, 'wb') };
        say(`open ${count}: ${p.add(8).readU32()} Hz ${FORMATS[p.add(0x14).readU32()]} ${p.add(4).readU32()} ch, after 0 refused`);
      }
      if (s.bytes >= LIMIT) return;
      s.file.write(args[1].readByteArray(n)); s.bytes += n;
    }
  });
  Interceptor.attach(lib.getExportByName('proxy_close'), {
    onEnter(args) {
      const key = args[0].toString(), s = streams[key];
      if (s) { s.file.close(); say(`close ${s.n}: ${s.bytes} bytes`); delete streams[key]; }
    }
  });
  Interceptor.attach(lib.getExportByName('proxy_scan_rates'), {
    onLeave(result) {
      try { new File(DIR + 'usb_norate', 'r').close(); } catch (_) { return; }
      say(`rate refused, was ${result.toInt32()}`);
      result.replace(ptr(-22));
    }
  });
  Interceptor.attach(lib.getExportByName('profile_is_format_valid'), {
    onEnter(args) { this.format = args[1].toInt32(); },
    onLeave(result) {
      let without;
      try { without = File.readAllText(DIR + 'usb_noformat').split(' ').map(Number); } catch (_) { return; }
      if (!without.includes(this.format)) return;
      say(`format ${FORMATS[this.format]} denied, was ${result.toInt32()}`);
      result.replace(ptr(0));
    }
  });
  say('attached');
} catch (e) { say(`error ${e}`); }
