#!/usr/bin/env python3
"""Exercise recovery with delayed resets, unavailable HAL and disabled module."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]/'modules/main'

class RecoveryTests(unittest.TestCase):
    def run_shell(self, script):
        with tempfile.TemporaryDirectory() as d:
            prelude = '''
sed "s#/proc/#$PWD/#" "$RECOVERY" > recovery.sh; . ./recovery.sh
MODDIR=$PWD
input() { mkdir -p asound/card0/pcm1c/sub0; echo "$1" > asound/card0/pcm1c/sub0/status; }
printf 5 > mode
echo 0 > clock
: > writes
: > dolby.log
log() { echo "$*" >> dolby.log; }
enabled() { [ ! -e disabled ]; }
read_mode() { [ -e unavailable ] || cat mode; }
timeout() { cat clock >> writes; echo 6 > mode; }
sleep() {
    now=$(cat clock); now=$((now + $1)); echo "$now" > clock
    # Model Fire OS overwriting bypass at delayed startup milestones.
    case "$now" in 5|20|60) echo 5 > mode ;; esac
    if [ -e disable_at_5 ] && [ "$now" -ge 5 ]; then touch disabled; fi
}
'''
            return subprocess.run(['sh', '-c', prelude + script], cwd=d,
                env={'RECOVERY': str(ROOT/'scripts/recovery.sh'), 'PATH': '/usr/bin:/bin'},
                capture_output=True, text=True, check=True).stdout.strip()

    def test_real_event_shapes_and_irrelevant_events(self):
        result = self.run_shell('''
for event in 'I/power_screen_state( 8495): [1,0,0,0]' \
 'I/boot_progress_enable_screen( 8495): 263743' \
 'E/AudioService( 8495): Audioserver started.' \
 'I/power_screen_state( 8495): [0,0,0,0]' \
 'E/AudioService( 8495): Audioserver died.' \
 'I/unrelated( 8495): [1,0]' \
 'E/OtherAudioService( 8495): Audioserver started.'; do
 event_reason "$event" || echo Ignored
done
''')
        self.assertEqual(result.splitlines(), ['Resume','FrameworkRestart','AudioRestart'] + ['Ignored']*4)

    def test_restart_catches_late_reset(self):
        for reason in ['FrameworkRestart', 'AudioRestart']:
            self.assertEqual(self.run_shell(f'reconcile {reason}; cat writes; cat mode').splitlines(),
                             ['0','5','20','60','6'])

    def test_resume_keeps_existing_window(self):
        self.assertEqual(self.run_shell('reconcile Resume; cat writes; cat clock').splitlines(),
                         ['0','5','20','20'])

    def test_unavailable_hal_is_bounded(self):
        self.assertEqual(self.run_shell('touch unavailable; reconcile AudioRestart; wc -l < writes; cat clock').split(), ['0','60'])

    def test_mode_held_for_the_hdmi_input(self):
        held = 'input "state: RUNNING"; getprop() { if [ "$1" = ro.product.device ]; then echo "${DEVICE:-gazelle}"; else echo "$PROPERTY"; fi; }; timeout() { cat clock >> writes; return "$SET"; }; '
        for reason, answer, prop, result, note in [
                ('Boot', '5', '6', 0, 'BYPASS follows when it closes'),
                ('Resume', '5', '5', 0, 'checks failed'),
                ('AudioRestart', '5', '6', 1, 'checks failed')]:
            self.assertIn(note, self.run_shell(
                f'PROPERTY={prop}; SET={result}; {held} reconcile {reason}; tail -1 dolby.log'), (reason, answer, prop))
        # No answer from the HAL: the property can be from before it stopped.
        self.assertIn('checks failed', self.run_shell(
            f'PROPERTY=6; SET=0; {held} touch unavailable; reconcile AudioRestart; tail -1 dolby.log'))

        # Nor without the input: the property stays when it closes, and when the HAL restarts.
        for state in ['input closed', 'rm -r asound']:
            self.assertIn('checks failed', self.run_shell(
                f'PROPERTY=6; SET=0; {held} {state}; reconcile AudioRestart; tail -1 dolby.log'), state)

        # Once the HAL holds it back, more sets are no use.
        self.assertEqual(self.run_shell(f'PROPERTY=6; SET=0; {held} reconcile Boot; cat writes').split(), ['0'])

        # aparam can abort on its way out: one set that succeeded is enough.
        self.assertIn('BYPASS follows', self.run_shell(
            f'PROPERTY=6; {held} timeout() {{ cat clock >> writes; [ "$(cat clock)" != 0 ] || return 134; }}; '
            'reconcile Boot; tail -1 dolby.log'))
        # Only the Cube 3's HAL is known to do this.
        self.assertIn('checks failed', self.run_shell(
            f'DEVICE=karat; PROPERTY=6; SET=0; {held} reconcile Boot; tail -1 dolby.log'))

    def test_after_the_input_one_set_is_enough(self):
        self.assertEqual(self.run_shell('reconcile HdmiInput; cat writes; cat clock').split(), ['0', '0'])
        # Unless it doesn't take.
        self.assertEqual(self.run_shell(
            'timeout() { cat clock >> writes; [ "$(cat clock)" = 0 ] || echo 6 > mode; }; sleep() { echo $(($(cat clock)+$1)) > clock; }; '
            'reconcile HdmiInput; cat writes; cat clock').split(), ['0', '5', '5'])

    def test_disable_cancels_followups(self):
        self.assertEqual(self.run_shell('touch disable_at_5; reconcile AudioRestart || echo Cancelled; cat writes').splitlines(), ['Cancelled','0'])

    def test_already_correct_mode_has_no_write(self):
        self.assertEqual(self.run_shell('sleep() { :; }; echo 6 > mode; reconcile AudioRestart; wc -l < writes'), '0')

if __name__ == '__main__':
    unittest.main()
