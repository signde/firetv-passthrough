#!/usr/bin/env python3
"""Run the real Dolby worker while the HAL holds BYPASS back for the HDMI input, as with a USB DAC on a Cube 3."""
from pathlib import Path
import os, signal, subprocess, tempfile, time, unittest

SCRIPTS = Path(__file__).resolve().parents[1]/'modules/main/scripts'

# The HAL: while the input is open, a new mode only goes to the property, and it isn't changed to afterwards either.
STUBS = {
    'getprop': """case "$1" in
 ro.product.device) echo gazelle ;;
 vendor.media.audio.hal.hdmi.format) cat "$TEST/property" ;;
 *) echo 1 ;;
esac""",
    'aparam': """if [ "$1" = get ]; then echo "hdmi_format=$(cat "$TEST/mode")"; exit; fi
echo set >> "$TEST/sets"
echo "${3#*=}" > "$TEST/property"
if [ ! -e "$TEST/open" ]; then echo "${3#*=}" > "$TEST/mode"; fi""",
    'inotifyd': """echo "$$ $*" >> "$TEST/watches"
while [ -e "$TEST/open" ]; do sleep 0.02; done
printf 'w\\t%s\\n' "$TEST/snd/pcmC0D1c" "$TEST/snd/pcmC0D2c"
exec sleep 60""",
    'logcat': """echo "$$" >> "$TEST/logcats"
while [ ! -e "$TEST/screen-on" ]; do sleep 0.02; done
rm -f "$TEST/screen-on"
echo 'I/power_screen_state( 1): [1,0,0,0]'
exec sleep 60""",
}

def alive(pid):
    try: return Path(f'/proc/{pid}/stat').read_text().split(') ')[1][0] != 'Z'
    except FileNotFoundError: return False

class HdmiInputTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(); self.addCleanup(folder.cleanup)
        self.base = base = Path(folder.name)
        for name in ('bin', 'snd', 'module/scripts'): (base/name).mkdir(parents=True)
        for name in ('pcmC0D1c', 'pcmC0D2c', 'pcmC0D1p', 'pcmC2D0c', 'controlC0'): (base/'snd'/name).touch()
        for name, body in STUBS.items():
            (base/'bin'/name).write_text('#!/bin/sh\n'+body+'\n'); (base/'bin'/name).chmod(0o755)
        for name in ('dolby-service.sh', 'recovery.sh'):
            text = (SCRIPTS/name).read_text().replace('/system/bin/', f'{base}/bin/').replace('/dev/snd/', f'{base}/snd/')
            (base/'module/scripts'/name).write_text(text.replace('/dev/', f'{base}/'))
        (base/'mode').write_text('5\n'); (base/'property').write_text('5\n')

    def start(self):
        worker = subprocess.Popen(['sh', '-c', """
flock() { return 0; }
timeout() { shift; "$@"; }
sleep() { command sleep 0.01; }
. "$MODDIR/scripts/dolby-service.sh"
"""], env={**os.environ, 'PATH': f'{self.base}/bin:'+os.environ['PATH'], 'TEST': str(self.base),
           'MODDIR': str(self.base/'module')}, start_new_session=True)
        def stop():
            try: os.killpg(worker.pid, signal.SIGKILL)
            except ProcessLookupError: pass
            worker.wait()
        self.addCleanup(stop)
        return worker

    def text(self, name):
        path = self.base/name
        return path.read_text() if path.exists() else ''

    def until(self, check, what):
        end = time.monotonic()+10
        while not check():
            self.assertLess(time.monotonic(), end, what+'\n'+self.text('module/dolby.log'))
            time.sleep(0.02)

    def test_input_open_at_start(self):
        (self.base/'open').touch()
        self.start()
        self.until(lambda: self.text('module/dolby.log').count('HdmiInput checks complete: the HDMI input is open') == 1, 'waits')
        sets = self.text('sets')
        time.sleep(0.3)
        self.assertEqual(self.text('sets'), sets, 'the HAL is asked nothing while the input stays open')
        self.assertEqual(self.text('mode'), '5\n')
        watch, arguments = self.text('watches').strip().split(' ', 1)
        self.assertEqual(arguments, f'- {self.base}/snd/pcmC0D1c:w0 {self.base}/snd/pcmC0D2c:w0')
        # Waking the Cube with the input open checks again, but one wait is enough.
        (self.base/'screen-on').touch()
        self.until(lambda: 'Resume checks complete: the HDMI input is open' in self.text('module/dolby.log'), 'resume')
        time.sleep(0.1)
        self.assertEqual(len(self.text('watches').splitlines()), 1)
        (self.base/'open').unlink()
        self.until(lambda: 'HdmiInput checks complete: hdmi_format=6' in self.text('module/dolby.log'), 'closed')
        self.assertEqual(self.text('mode'), '6\n')
        self.until(lambda: not alive(watch) and not list(self.base.glob('firetv_hdmi_input*')), 'the wait ends')

    def test_input_closed_before_the_watch(self):
        (self.base/'open').touch()
        script = self.base/'bin/inotifyd'
        script.write_text('#!/bin/sh\necho "$$ $*" >> "$TEST/watches"\nrm -f "$TEST/open"\nexec sleep 60\n')
        self.start()
        self.until(lambda: 'HdmiInput checks complete: hdmi_format=6' in self.text('module/dolby.log'), 'no event came')
        self.assertEqual(self.text('mode'), '6\n')

    def test_no_wait_without_the_input(self):
        self.start()
        self.until(lambda: 'Recovery listener started' in self.text('module/dolby.log'), 'start')
        time.sleep(0.2)
        self.assertEqual((self.text('mode'), self.text('watches')), ('6\n', ''))

    def test_a_watch_that_fails_is_reported_and_tried_again(self):
        (self.base/'open').touch()
        script = self.base/'bin/inotifyd'; works = script.read_text()
        script.write_text('#!/bin/sh\nexit 1\n')
        self.start()
        self.until(lambda: 'The HDMI input cannot be watched' in self.text('module/dolby.log'), 'said nothing')
        self.until(lambda: not list(self.base.glob('firetv_hdmi_input*')), 'pipe left behind')
        self.assertEqual(self.text('mode'), '5\n')
        script.write_text(works); (self.base/'screen-on').touch()
        self.until(lambda: self.text('watches'), 'not tried again on wake')
        (self.base/'open').unlink()
        self.until(lambda: self.text('mode') == '6\n', 'closed')

    def test_nothing_is_set_once_the_module_is_disabled(self):
        (self.base/'open').touch()
        self.start()
        self.until(lambda: 'HdmiInput checks complete' in self.text('module/dolby.log'), 'waits')
        sets = self.text('sets'); watch = self.text('watches').split()[0]
        (self.base/'module/disable').touch(); (self.base/'open').unlink()
        self.until(lambda: not alive(watch), 'the wait ends')
        self.assertEqual((self.text('sets'), self.text('mode')), (sets, '5\n'))

    def test_stopping_the_worker_ends_the_wait(self):
        (self.base/'open').touch()
        worker = self.start()
        self.until(lambda: 'HdmiInput checks complete' in self.text('module/dolby.log'), 'waits')
        watch = self.text('watches').split()[0]
        worker.terminate()
        self.until(lambda: not alive(watch) and not list(self.base.glob('*.fifo')), 'left behind')
        self.assertEqual(self.text('mode'), '5\n')

if __name__ == '__main__':
    unittest.main()
