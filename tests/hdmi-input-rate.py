#!/usr/bin/env python3
"""The HDMI input's own rate (scripts/hdmi-input-rate.sh) in an isolated harness."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET

SCRIPT = Path(__file__).resolve().parents[1]/'modules/main/scripts/hdmi-input-rate.sh'
# The parts of Fire OS's audio list that the script changes, or must not.
POLICY = '''<?xml version="1.0" encoding="UTF-8"?>
<module name="primary" halVersion="2.0">
    <mixPorts>
        <mixPort name="primary output" role="source" flags="AUDIO_OUTPUT_FLAG_PRIMARY"/>
        <mixPort name="primary_input" role="sink" maxActiveCount="0">
            <profile name="" format="AUDIO_FORMAT_PCM_16_BIT" samplingRates="8000,16000,48000"
                     channelMasks="AUDIO_CHANNEL_IN_MONO,AUDIO_CHANNEL_IN_STEREO"/>
        </mixPort>
    </mixPorts>
    <routes>
        <route type="mix" sink="HDMI-Out" sources="primary output"/>
        <route type="mix" sink="primary_input" sources="BT-SCO-Headset-In,HDMI-In,HDMI-Arc-In"/>
    </routes>
</module>
'''
# The expected result, written out here on its own.
CHANGED = POLICY.replace('        <mixPort name="primary_input"', '        <mixPort name="hdmi_input" role="sink" maxActiveCount="0">'
                         '<profile name="" format="AUDIO_FORMAT_PCM_16_BIT" samplingRates="48000" '
                         'channelMasks="AUDIO_CHANNEL_IN_STEREO"/></mixPort><mixPort name="primary_input"').replace(
    'sources="BT-SCO-Headset-In,HDMI-In,HDMI-Arc-In"/>', 'sources="BT-SCO-Headset-In"/>'
    '<route type="mix" sink="hdmi_input" sources="HDMI-In,HDMI-Arc-In"/>')
STUBS = {
    'getprop': '''case "$1" in
    ro.build.display.id) echo "${TEST_BUILD-PS7718.5826N}" ;;
    init.svc.audioserver) cat "$TEST/audio" 2>/dev/null ;;
esac''',
    'log': 'echo "$*" >> "$TEST/log"',
    'chcon': '[ "$BREAK" != chcon ] && echo "$1" >> "$TEST/chcon"',
    # empty: says it worked, but the list stays as it was.
    'mount': '''[ "$BREAK" != mount ] && [ "$1 $2" = "-o bind" ] || exit 1
cp "$4" "$TEST/under"
[ "$BREAK" = empty ] || cp "$3" "$4"
echo "$4" >> "$TEST/mounts"''',
    'umount': 'cp "$TEST/under" "$1" && echo "-$1" >> "$TEST/mounts"',
}


def sha(text):
    return hashlib.sha256(text.encode()).hexdigest()


class HdmiInputRate(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='hdmi-input-rate-')
        self.addCleanup(self.temp.cleanup)
        self.base = Path(self.temp.name)
        self.module, self.bin, self.dev = self.base/'module', self.base/'bin', self.base/'dev'
        self.policy = self.base/'policy.xml'
        for folder in (self.module, self.bin, self.dev):
            folder.mkdir()
        for name, text in STUBS.items():
            self.stub(name, text)
        text = SCRIPT.read_text()
        for name, value in (('policy', self.policy), ('stock', sha(POLICY)), ('changed', sha(CHANGED))):
            lines = [line for line in text.splitlines() if line.startswith(f'{name}=')]
            self.assertEqual(len(lines), 1, name)
            text = text.replace(lines[0] + '\n', f'{name}={value}\n')
        self.assertEqual(text.count('mktemp /dev/'), 1)
        self.script = self.base/'hdmi-input-rate.sh'
        self.script.write_text(text.replace('mktemp /dev/', f'mktemp {self.dev}/'))
        self.policy.write_text(POLICY)

    def stub(self, name, text):
        (self.bin/name).write_text('#!/bin/sh\n' + text + '\n')
        (self.bin/name).chmod(0o755)

    def run_script(self, command, **env):
        return subprocess.run(['sh', str(self.script), str(self.module), command], capture_output=True, text=True, timeout=10,
                              env={**os.environ, 'PATH': f'{self.bin}:{os.environ["PATH"]}', 'TEST': str(self.base), **env})

    def start(self, code=0, **env):
        run = self.run_script('start', **env)
        self.assertEqual((run.returncode, run.stdout, run.stderr), (code, '', ''))
        self.assertEqual(list(self.dev.iterdir()), [], 'no copy left behind')

    def status(self, **env):
        run = self.run_script('status', **env)
        self.assertEqual((run.returncode, run.stderr), (0, ''))
        return run.stdout.strip()

    def read(self, name):
        path = self.base/name
        return path.read_text() if path.exists() else ''

    def test_only_the_hdmi_input_changes(self):
        self.assertEqual(self.status(), '0')
        self.start()
        self.assertEqual(self.policy.read_text(), CHANGED)
        self.assertEqual((self.status(), self.read('log'), self.read('mounts')), ('1', '', f'{self.policy}\n'))
        self.assertEqual(self.read('chcon'), 'u:object_r:vendor_configs_file:s0\n')
        before, after = ET.fromstring(POLICY), ET.fromstring(self.policy.read_text())

        def view(tree):
            ports = {port.get('name'): [profile.attrib for profile in port.iter('profile')] for port in tree.iter('mixPort')}
            return ports, {route.get('sink'): route.get('sources') for route in tree.iter('route')}
        (ports, routes), (old_ports, old_routes) = view(after), view(before)
        self.assertEqual(ports.pop('hdmi_input'), [{'name': '', 'format': 'AUDIO_FORMAT_PCM_16_BIT', 'samplingRates': '48000',
                                                    'channelMasks': 'AUDIO_CHANNEL_IN_STEREO'}])
        self.assertEqual(routes.pop('hdmi_input'), 'HDMI-In,HDMI-Arc-In')
        # The headset's microphone keeps its rates, and every other entry stays.
        self.assertEqual(ports, old_ports)
        self.assertEqual(routes.pop('primary_input'), 'BT-SCO-Headset-In')
        del old_routes['primary_input']
        self.assertEqual(routes, old_routes)

    def refused(self, why, policy=POLICY, mounts='', **env):
        self.policy.write_text(policy)
        for name in ('log', 'mounts'):
            (self.base/name).unlink(missing_ok=True)
        self.start(code=1, **env)
        self.assertEqual((self.policy.read_text(), self.read('mounts')), (policy, mounts), why)
        self.assertEqual(self.read('log'), f'-t FireTVAV Could not set the HDMI input to 48 kHz: {why}\n')

    def test_unfamiliar_systems_are_left_alone(self):
        self.refused('not tested on this Fire OS build', TEST_BUILD='PS7717.5741N')
        self.assertEqual(self.status(TEST_BUILD='PS7717.5741N'), 'unavailable')
        self.refused('unfamiliar audio list', policy=POLICY + '\n')
        self.assertEqual(self.status(), 'unavailable')
        # Another module has made the same change already: it is in place, and nothing is put over it.
        self.refused('unfamiliar audio list', policy=CHANGED)
        self.assertEqual(self.status(), '1')

    def test_too_late_changes_nothing(self):
        (self.base/'audio').write_text('running\n')
        self.refused('the audio service is running already')
        self.assertEqual(self.status(), 'failed')

    def test_a_failure_leaves_fire_os_s_list(self):
        for why, broken in (('file permissions', 'chcon'), ('replacing the audio list', 'mount')):
            self.refused(why, BREAK=broken)
        self.refused('the audio list did not change', BREAK='empty', mounts=f'{self.policy}\n-{self.policy}\n')
        self.stub('sed', 'exit 1')
        self.refused('the changed list is not as expected')
        self.assertEqual(self.status(), 'failed')
        # The next start tries again.
        (self.bin/'sed').unlink()
        self.start()
        self.assertEqual(self.status(), '1')
        self.assertFalse((self.module/'hdmi-input-rate.failed').exists())

    def test_unknown_command(self):
        self.assertEqual(self.run_script('').returncode, 2)
        self.assertEqual(self.policy.read_text(), POLICY)


if __name__ == '__main__':
    unittest.main(verbosity=2)
