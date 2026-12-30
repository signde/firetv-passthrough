"""Run the monitor loop with a fixed SSM PID and a stand-in for frida-inject."""
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]/'modules/main'
script = (ROOT/'scripts/audio-overlay.sh').read_text()
with tempfile.TemporaryDirectory() as tmp:
    base = Path(tmp)
    (base/'scripts').mkdir()
    (base/'bin').mkdir()
    config = base/'config.sh'
    config.write_text('ENABLE_AUDIO_OVERLAY=1\n')
    prefs = base/'prefs.xml'
    state = base/'firetv-av-ssm.state'
    calls = base/'calls'
    calls.touch()
    # Keep the real preference reader, lifecycle, state transitions and cleanup.
    script = (script.replace('/dev/firetv-av-ssm', tmp+'/firetv-av-ssm')
              .replace('/data/adb/magisk/busybox flock -n 7', 'true')
              .replace('/data/user/0/com.amazon.ssm/shared_prefs/com.amazon.ssm_preferences.xml', str(prefs)))
    watcher = base/'scripts/audio-overlay.sh'
    watcher.write_text("""
getprop() { echo gazelle; }
pm() { echo package:/system/priv-app/SystemStatusMonitor/SystemStatusMonitor.apk; }
dumpsys() { printf 'userId=10053\\nversionName=5.01\\n'; }
pidof() { echo 123; }
stat() { echo 10053; }
sleep() { command sleep 0.05; }
""" + script)
    injector = base/'bin/frida-inject'
    injector.write_text(f'#!{sys.executable}\n' + """
import signal
signal.signal(signal.SIGINT, lambda *_: exit(0))
with open('calls', 'a') as events:
    print('start', file=events)
print('FTAV_SSM_READY', flush=True)
signal.pause()
""")
    injector.chmod(0o700)
    proc = subprocess.Popen(['sh', str(watcher)], cwd=tmp, start_new_session=True)

    def expect(status, starts):
        for _ in range(150):
            assert proc.poll() is None, 'watcher exited'
            if state.exists() and state.read_text().strip() == status:
                break
            time.sleep(.02)
        else:
            raise AssertionError('expected '+status)
        assert calls.read_text().splitlines() == ['start'] * starts

    on = '<map>\n    <boolean name="enable_advanced_metrics" value="true" />\n</map>\n'
    try:
        expect('waiting', 0)
        prefs.write_text(on)
        expect('active', 1)
        prefs.write_text(on.replace('true', 'false') + on.replace('advanced', 'developer'))
        expect('waiting', 1)
        prefs.write_text(on)
        expect('active', 2)
        prefs.unlink()
        expect('waiting', 2)
        prefs.write_text(on)
        expect('active', 3)
        config.write_text('ENABLE_AUDIO_OVERLAY=0\n')
        assert proc.wait(timeout=3) == 0
        assert not state.exists()
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=3)
print('PASS: Advanced Options off, on, off, same-process reattach, missing preferences and module off')
