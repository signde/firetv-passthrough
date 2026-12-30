#!/usr/bin/env python3
"""Test a signed distribution and simulate Magisk staging in a private directory."""
from pathlib import Path
import hashlib
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
main, pcm = 'firetv_passthrough', 'firetv_native_pcm'
props = dict(line.split('=', 1) for line in (root/'modules/main/module.prop').read_text().splitlines())
version = props['version'].split('-')[0]
code = props['versionCode']
manifest = root/'dist/firetv-av-update.txt'
source = root/'settings-app/src/net/signde/firetvav/Release.java'


def signed(d):
    subprocess.run(['javac', '-d', d, source], check=True)
    for dest, name in [('manifest', manifest), ('main.zip', root/f'dist/firetv-av-v{version}.zip'),
                       ('pcm.zip', root/f'dist/firetv-av-native-pcm-v{version}.zip')]:
        shutil.copy(name, d/dest)

    def check(ok, previous='1', mode='pair', old='0.0.1'):
        digest = hashlib.sha256((d/'manifest').read_bytes()).hexdigest()
        run = subprocess.run(['java', '-cp', d, 'net.signde.firetvav.Release', d, digest, previous, old, mode],
                             capture_output=True, text=True)
        assert (run.returncode == 0) == ok, run.stderr
        if ok:
            assert run.stdout.strip() == code

    check(True)
    check(False, previous=code)
    check(False, old=version)
    for file in ['manifest', 'main.zip', 'pcm.zip']:
        path = d/file
        original = path.read_bytes()
        path.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
        check(False)
        if file == 'pcm.zip':
            check(True, mode='single')
        path.write_bytes(original)
    print('PASS: signatures, both ZIPs, tampering, main only, version and code downgrade guards')


def simulate(d, case):
    # Substitute paths and device commands. Run the real installer control flow, including EXIT cleanup.
    live = d/'modules'
    pending = d/'modules_update'
    pending.mkdir()
    pair = case not in ('single', 'single_with_enabled_companion')
    disabled = case in ('single', 'pair_with_disabled_companion')
    for name in [main, pcm]:
        m = live/name
        m.mkdir(parents=True)
        (m/'module.prop').write_text(f'id={name}\nversionCode=1\nversion=0.0.1\n')
        (m/'config.sh').write_text('EXAMPLE=1\n')
    (live/main/'verify-firmware.sh').write_text('verify_firmware() { FIRMWARE_PROFILE=ps; }\n')
    if disabled:
        (live/pcm/'disable').touch()
    if case == 'busy':
        (pending/'foreign').touch()
    magisk = d/'magisk/magisk'
    magisk.parent.mkdir()
    magisk.write_text('''#!/bin/sh
set -e
case "$2" in *main.zip) id=firetv_passthrough ;; *) id=firetv_native_pcm ;; esac
dir=modules_update/$id
mkdir -p "$dir/bin" "$dir/system/app/FireTVAV"
touch "$dir/bin/FireTVAV.apk" "$dir/system/app/FireTVAV/FireTVAV.apk"
echo "id=$id" > "$dir/module.prop"
echo versionCode=2 >> "$dir/module.prop"
cp "$dir/module.prop" "modules/$id/module.prop"
touch "modules/$id/update"
cp "modules/$id/config.sh" "$dir"
case "$CASE:$id" in
    fail:firetv_native_pcm) exit 1 ;;
    settings:firetv_passthrough) echo EXAMPLE=0 > "$dir/config.sh" ;;
esac
''')
    magisk.chmod(0o700)
    worker = (root/'modules/main/scripts/update.sh').read_text()
    worker = worker.replace('base=/data/adb', 'base=$PWD').replace('/dev/firetv-av-', './firetv-av-')
    worker = worker.replace('/system/bin/content', 'content').replace('/system/bin/app_process', 'app_process')
    worker = worker.replace('/system/bin/reboot', 'touch restarted')
    mocks = r'''
flock() { :; }
df() { echo 'data 1 2 500000'; }
getprop() { case "$1" in ro.product.device) echo gazelle ;; *) echo 28 ;; esac; }
pm() { echo package:/system/app/FireTVAV/FireTVAV.apk; }
app_process() { echo 2; }
sha256sum() { :; }
sync() { :; }
unzip() { echo reviewed; }
content() {
    case "$*" in
      *claim*) echo "Result: Bundle[{value=00000000-0000-0000-0000-000000000000:0000000000000000000000000000000000000000000000000000000000000000:$MODE}]" ;;
      *progress*) echo "$*" >> messages ;;
      *) echo payload ;;
    esac
}
'''
    command = 'export CASE=' + case + '\nMODE=' + ('pair' if pair else 'single') + '\n' + mocks + worker
    run = subprocess.run(['sh', '-c', command], cwd=d)
    ok = case in ('pair', 'single')
    assert (run.returncode == 0) == ok and (d/'restarted').exists() == ok, case
    assert (pending/main).exists() == ok and (pending/pcm).exists() == (ok and pair)
    assert (live/pcm/'disable').exists() == disabled
    if case in ('single_with_enabled_companion', 'pair_with_disabled_companion'):
        assert 'companion' in (d/'messages').read_text()
    if not ok:
        for name in [main, pcm]:
            assert 'versionCode=1' in (live/name/'module.prop').read_text()
            assert not (live/name/'update').exists()
        assert (pending/'foreign').exists() == (case == 'busy')
    print('PASS:', case)


with tempfile.TemporaryDirectory() as tmp:
    signed(Path(tmp))
for case in ('pair', 'single', 'single_with_enabled_companion', 'pair_with_disabled_companion',
             'busy', 'fail', 'settings'):
    with tempfile.TemporaryDirectory() as tmp:
        simulate(Path(tmp), case)
