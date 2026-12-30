#!/usr/bin/env python3
"""The Zygisk companion's install and boot scripts (native-pcm/) in an isolated shell harness."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class NativePcm(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='native-pcm-')
        self.base = Path(self.temp.name)
        self.adb = self.base/'adb'
        self.module = self.base/'module'
        self.ftav = self.adb/'modules/firetv_passthrough'
        self.ftav.mkdir(parents=True)
        self.module.mkdir()
        for name in ('module.prop', 'customize.sh', 'post-fs-data.sh', 'config.sh'):
            text = (ROOT/'native-pcm'/name).read_text().replace('/data/adb', str(self.adb))
            text = text.replace('/vendor/etc/usb_audio_policy_configuration.xml', str(self.base/'usb-policy'))
            (self.module/name).write_text(text)
        (self.module/'zygisk').mkdir()
        (self.module/'zygisk/armeabi-v7a.so').write_bytes(b'test-library')
        manifest = ''.join(hashlib.sha256(p.read_bytes()).hexdigest() + '  ' + p.relative_to(self.module).as_posix() + '\n'
                           for p in sorted(self.module.rglob('*')) if p.is_file()
                           and p.name not in ('customize.sh', 'config.sh'))
        (self.module/'payload.sha256').write_text(manifest)
        magisk = self.adb/'magisk'
        magisk.mkdir()
        (magisk/'magisk').write_text('#!/bin/sh\necho "value=$TEST_ZYGISK"\n')
        (magisk/'magisk').chmod(0o755)

    def tearDown(self):
        self.temp.cleanup()

    def run_shell(self, command, **env):
        bootstrap = '''
getprop() { case "$1" in ro.product.device) echo "$TEST_DEVICE";; ro.build.version.sdk) echo "$TEST_SDK";; esac; }
abort() { echo "$*" >&2; exit 1; }
ui_print() { echo "$*"; }
set_perm_recursive() { :; }
set_perm() { chmod "$4" "$1"; }
'''
        return subprocess.run(['sh', '-c', bootstrap + command, str(self.module/'post-fs-data.sh')],
                              env={**os.environ, 'MODPATH': str(self.module), 'BOOTMODE': 'true',
                                   'TEST_DEVICE': 'gazelle', 'TEST_SDK': '28', 'TEST_ZYGISK': '1', **env},
                              capture_output=True, text=True, timeout=10)

    def install(self, **env):
        return self.run_shell('. "$MODPATH/customize.sh"', **env)

    def test_install_on_cube3_only(self):
        self.assertEqual(self.install().returncode, 0)
        for env in ({'TEST_DEVICE': 'karat'}, {'TEST_SDK': '30'}, {'BOOTMODE': 'false'}):
            self.assertNotEqual(self.install(**env).returncode, 0, env)
        (self.module/'zygisk/armeabi-v7a.so').write_bytes(b'corrupt')
        self.assertNotEqual(self.install().returncode, 0)

    def test_install_notes_zygisk_and_the_setting(self):
        (self.ftav/'config.sh').write_text('ENABLE_NATIVE_RATE_PCM=0\n')
        result = self.install(TEST_ZYGISK='0')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('Zygisk is off', result.stdout)
        self.assertIn('Turn on Native-rate PCM', result.stdout)
        (self.ftav/'config.sh').write_text('ENABLE_NATIVE_RATE_PCM=1\n')
        result = self.install()
        self.assertNotIn('Zygisk is off', result.stdout)
        self.assertNotIn('Turn on Native-rate PCM', result.stdout)

    def test_update_keeps_settings(self):
        old = self.adb/'modules/firetv_native_pcm'
        old.mkdir(parents=True)
        fresh = (self.module/'config.sh').read_text()
        # From a version without HIRES_HANDOFF: it stays off.
        for text, mono, handoff in (('MONO_MOVIE_CENTER=1\n', 1, 0),
                                    ('MONO_MOVIE_CENTER=0\nHIRES_HANDOFF=1\n', 0, 1),
                                    ('MONO_MOVIE_CENTER=1\nHIRES_HANDOFF=0\n', 1, 0)):
            (old/'config.sh').write_text(text)
            (self.module/'config.sh').write_text(fresh)
            self.assertEqual(self.install().returncode, 0)
            self.assertEqual((self.module/'config.sh').read_text(),
                             fresh.replace('MONO_MOVIE_CENTER=0', f'MONO_MOVIE_CENTER={mono}')
                             .replace('HIRES_HANDOFF=0', f'HIRES_HANDOFF={handoff}'))

    def test_loads_into_apps_only_with_native_rate_pcm_on(self):
        boot = 'sh "$MODPATH/post-fs-data.sh"'
        active = self.module/'active'
        for setting, marker, expected in ((1, None, True), (0, None, False), (1, 'disable', False),
                                          (1, 'remove', False), (None, None, False)):
            for name in ('config.sh', 'disable', 'remove'):
                (self.ftav/name).unlink(missing_ok=True)
            if setting is not None:
                (self.ftav/'config.sh').write_text(f'ENABLE_FEL=1\nENABLE_NATIVE_RATE_PCM={setting}\n')
            if marker:
                (self.ftav/marker).touch()
            self.assertEqual(self.run_shell(boot).returncode, 0)
            self.assertEqual(active.exists(), expected, (setting, marker))

    def test_opens_usb_dac_tracks_as_32_bit_only_with_direct_usb_on(self):
        usb, policy = self.module/'usb-direct', self.base/'usb-policy'
        direct_output, stock = '<mixPort name="usb_device direct"/>', '<mixPort name="usb_device output"/>'
        for pcm, direct, marker, listed, expected in (
                (1, 1, None, direct_output, True), (1, 0, None, direct_output, False), (1, None, None, direct_output, False),
                (1, 1, 'disable', direct_output, False), (0, 1, None, direct_output, False),
                # On, but not there: another build, a failure, or Fire TV AV starts after this. It sets the marker then.
                (1, 1, None, stock, False), (1, 1, None, direct_output, True), (1, 1, None, None, False)):
            policy.unlink(missing_ok=True)
            if listed:
                policy.write_text(listed)
            (self.ftav/'disable').unlink(missing_ok=True)
            (self.ftav/'config.sh').write_text(f'ENABLE_NATIVE_RATE_PCM={pcm}\n' +
                                               ('' if direct is None else f'ENABLE_USB_DIRECT={direct}\n'))
            if marker:
                (self.ftav/marker).touch()
            done = self.run_shell('sh "$MODPATH/post-fs-data.sh"')
            self.assertEqual((done.returncode, done.stderr), (0, ''))
            self.assertEqual(usb.exists(), expected, (pcm, direct, marker, listed))


unittest.main(argv=[__file__], verbosity=2)
