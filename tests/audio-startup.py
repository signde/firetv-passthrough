#!/usr/bin/env python3
"""Exercise the real DTS worker across a HAL replacement during attachment, and with a mode the HAL holds back."""
from pathlib import Path
import hashlib, os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]/'modules/main'
for scenario,expected,attempts in [('replace','ACTIVE',2),('same','ATTACH_FAILED',1),('repeated','BLOCKED',3),
 # held: the HDMI input is open, so the old mode stays until it closes. refused: a mode that isn't taken at all.
 # hung: no answer, with the property left from before. late: the set itself failed. stick: only the Cube 3's HAL holds back.
 # crash: held, and aparam aborts on its way out the first time, as Fire OS's does now and then.
 # stale: as held, but the input isn't open and the property is left from before. format: one of the input's two devices is
 # just being reopened. closing: the input closes right after the first set. stick-late: a failed set on the other model.
 ('held','ACTIVE',1),('refused','BYPASS_FAILED',0),('hung','BYPASS_FAILED',0),('late','BYPASS_FAILED',0),('stick','BYPASS_FAILED',0),('crash','ACTIVE',1),
 ('stale','BYPASS_FAILED',0),('format','ACTIVE',1),('closing','ACTIVE',1),('stick-late','BYPASS_FAILED',0)]:
 with tempfile.TemporaryDirectory() as d:
  base=Path(d);mod=base/'module';mod.mkdir();(mod/'bin').mkdir();proc=base/'proc';proc.mkdir()
  (mod/'scripts').mkdir()
  (mod/'scripts/native-rate-pcm.sh').write_bytes((root/'scripts/native-rate-pcm.sh').read_bytes())
  (mod/'scripts/recovery.sh').write_text((root/'scripts/recovery.sh').read_text().replace('/proc/',str(proc)+'/'))
  # The kernel's word on the HDMI input: devices 1 and 2. The others say nothing about it.
  is_open={'stale':(0,3),'closing':(0,3),'format':(2,)}.get(scenario,(1,2))
  for device in (0,1,2,3):
   state=proc/f'asound/card0/pcm{device}c/sub0/status';state.parent.mkdir(parents=True)
   state.write_text('state: RUNNING\nowner_pid   : 100\n' if device in is_open else 'closed\n')
  (mod/'config.sh').write_bytes((root/'config.sh').read_bytes())
  (base/'pid').write_text('100\n');(proc/'100').mkdir();(proc/'100/stat').write_text(' '.join(['0']*21+['1000']))
  (mod/'verify-firmware.sh').write_text('verify_firmware() { AUDIO_SERVICE=test; AUDIO_AGENT=runtime.js; FIRMWARE_PROFILE=test; return 0; }\n')
  (mod/'module.prop').write_text('version=test\n');(mod/'runtime.js').write_text('test')
  utility=base/'aparam';utility.write_text('''#!/bin/sh
[ "$1" = get ] || echo set >> "$TEST_ROOT/sets"
case "$SCENARIO" in
 hung) [ "$1" = get ] || exit 0 ;;
 late|stick-late) echo hdmi_format=5; [ "$1" = get ] || exit 1 ;;
 held|refused|stick|stale|format) echo hdmi_format=5 ;;
 closing) if [ "$(wc -l < "$TEST_ROOT/sets")" -gt 1 ]; then echo hdmi_format=6; else echo hdmi_format=5; fi 2>/dev/null ;;
 crash) echo hdmi_format=5; [ "$1" = get ] || [ -e "$TEST_ROOT/aborted" ] || { touch "$TEST_ROOT/aborted"; exit 134; } ;;
 *) echo hdmi_format=6 ;;
esac
''');utility.chmod(0o755)
  injector=mod/'bin/frida-inject';injector.write_text('''#!/bin/sh
n=$(cat "$TEST_ROOT/count" 2>/dev/null || echo 0); n=$((n+1)); echo "$n" > "$TEST_ROOT/count"
if [ "$SCENARIO" = same ]; then echo 'Unable to attach'; exit 1; fi
case "$SCENARIO" in held|crash|format|closing) first=1 ;; *) first= ;; esac
if [ -n "$first" ] || { [ "$SCENARIO" = replace ] && [ "$n" -gt 1 ]; }; then
 echo '{"kind":"ready"}'
 sleep 0.2
 touch "$MODDIR/disable"
 exit 0
fi
old=$(cat "$TEST_ROOT/pid"); new=$((old+1)); echo "$new" > "$TEST_ROOT/pid"
mkdir "$TEST_ROOT/proc/$new"
cp "$TEST_ROOT/proc/$old/stat" "$TEST_ROOT/proc/$new/stat"
rm -rf "$TEST_ROOT/proc/$old"
echo 'Unable to find process'
exit 1
''');injector.chmod(0o755)
  source=(root/'scripts/dts-service.sh').read_text().replace('/dev/firetv_dtshd',str(base/'state')).replace('/proc/',str(proc)+'/').replace('/system/bin/aparam',str(utility))
  (mod/'worker.sh').write_text(source)
  (mod/'payload.sha256').write_text(''.join(hashlib.sha256(p.read_bytes()).hexdigest()+'  '+str(p.relative_to(mod))+'\n' for p in mod.rglob('*') if p.is_file()))
  bootstrap='''
flock() { return 0; }
getprop() {
 case "$1,$SCENARIO" in
  vendor.media.audio.hal.hdmi.format,refused) echo 5 ;;
  vendor.media.audio.hal.hdmi.format,*) echo 6 ;;
  ro.product.device,stick*) echo karat ;;
  ro.product.device,*) echo gazelle ;;
  *) echo 1 ;;
 esac
}
pidof() { cat "$TEST_ROOT/pid"; }
sleep() { command sleep 0.01; }
timeout() { shift; "$@"; }
. "$MODDIR/worker.sh"
'''
  result=subprocess.run(['sh','-c',bootstrap],env={**os.environ,'MODDIR':str(mod),'TEST_ROOT':str(base),'SCENARIO':scenario},capture_output=True,text=True,timeout=10)
  assert (mod/'status.txt').exists(), (scenario, result.stderr)
  status=(mod/'status.txt').read_text()
  assert status.startswith(expected),(scenario,status,result.stderr,(mod/'dts.log').read_text())
  count=base/'count'
  assert (int(count.read_text()) if count.exists() else 0)==attempts,(scenario,(mod/'dts.log').read_text())
  assert (mod/'blocked').exists()==(scenario=='repeated')
  # At most two tries on the Cube 3, and the one it has always been on the other model.
  sets=len((base/'sets').read_text().split()) if (base/'sets').exists() else 0
  assert sets=={'replace':0,'same':0,'repeated':0,'refused':2,'late':2,'crash':2,'stale':2,'closing':2}.get(scenario,1),(scenario,sets)
  print('PASS:',scenario,status.strip(),'attempts=',attempts)
