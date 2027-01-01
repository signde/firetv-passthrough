#!/usr/bin/env python3
"""Exercise the unified installer and supervisor in an isolated shell harness.

Only device paths, firmware probing and Magisk functions are substituted.
Utility patching, payload hashes, migration and supervisor scripts are real.
"""
import argparse
import hashlib
import os
import re
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest

from installer import InstallerChecks, write_manifest

MODULES = Path(__file__).resolve().parents[1]/'modules'
ROOT = MODULES/'main'
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--stock', required=True, type=Path)
args = parser.parse_args()
STOCK = args.stock.read_bytes()
FIXED = '690cfd8c33e3c02d68c7e0d1c51415530907bcf41f1cf8784186ba17c897e4f2'
IDS = ('gazelle_ddplus_bypass', 'firetv_dtshd_passthrough', 'firetv_video')


class Unified(InstallerChecks, unittest.TestCase):
    payload_files = ('verify-firmware.sh', 'bin/frida-inject', 'scripts/legacy.sh')

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='unified-audio-')
        self.base = Path(self.temp.name)
        self.module = self.base/'module'
        self.adb = self.base/'adb'
        self.utility = self.base/'aparam'
        self.module.mkdir()
        self.utility.write_bytes(STOCK)
        self.utility.chmod(0o755)
        for name in ('customize.sh', 'service.sh', 'module.prop', 'scripts/legacy.sh',
                     'scripts/patch_karat_aparam.sh', 'scripts/set-mvc.sh', 'scripts/settings-event.sh',
                     'scripts/usb-direct.sh', 'action.sh', 'config.sh'):
            dest = self.module/name
            dest.parent.mkdir(exist_ok=True)
            dest.write_bytes((ROOT/name).read_bytes())
        (self.module/'bin').mkdir()
        (self.module/'bin/frida-inject').write_text('test-runtime')
        for payload in ('FireTVAV.apk', 'libfiretvav_iecpos.so'):
            (self.module/'bin'/payload).write_bytes(b'test-' + payload.encode())
        (self.module/'verify-firmware.sh').write_text('''
verify_firmware() { FIRMWARE_PROFILE=test-profile; [ "${TEST_VERIFY:-yes}" = yes ]; }
''')
        # Substitute only absolute device references, not $MODPATH/system/bin.
        for name in ('customize.sh', 'service.sh'):
            p = self.module/name
            s = p.read_text().replace('/data/adb', str(self.adb))
            s = s.replace(' /system/bin/aparam', f' "{self.utility}"')
            s = s.replace('/dev/firetv_passthrough.lock', str(self.base/'lock'))
            p.write_text(s)
        for worker, other in (('dolby', 'dts'), ('dts', 'dolby')):
            (self.module/f'scripts/{worker}-service.sh').write_text(f'''
trap 'touch "$MODDIR/{worker}.exit"' EXIT
touch "$MODDIR/{worker}.start"
i=0
while [ ! -f "$MODDIR/{other}.start" ]; do
    i=$((i+1)); [ "$i" -lt 100 ] || exit 19
    sleep 0.01
done
''')
        self.installer_template = (self.module/'customize.sh').read_bytes()
        write_manifest(self.module)

    def tearDown(self):
        self.temp.cleanup()

    def legacy(self, parent='modules', ident=IDS[0], marker=None):
        p = self.adb/parent/ident
        p.mkdir(parents=True, exist_ok=True)
        (p/'module.prop').write_text('id='+ident+'\n')
        if marker:
            (p/marker).touch()
        return p

    def run_shell(self, command, **env):
        bootstrap = '''
getprop() { case "$1" in ro.product.device) echo "$TEST_DEVICE";; sys.boot_completed) echo 1;; esac; }
abort() { echo "$*" >&2; exit 1; }
ui_print() { echo "$*"; }
set_perm_recursive() { [ "${TEST_PERMISSIONS:-yes}" = yes ]; }
set_perm() { chmod "$4" "$1"; }
flock() { return 0; }
'''
        return subprocess.run(['sh', '-c', bootstrap+command, str(self.module/'service.sh')],
                              env={**os.environ, 'MODPATH': str(self.module), 'BOOTMODE': 'true',
                                   'TEST_DEVICE': 'gazelle', **env},
                              capture_output=True, text=True, timeout=10)

    def install(self, **env):
        return self.run_shell('. "$MODPATH/customize.sh"', **env)

    def service(self, **env):
        return self.run_shell('. "$MODPATH/service.sh"', **env)

    def test_update_keeps_settings(self):
        cfg = self.module/'config.sh'
        defaults = cfg.read_text()
        old = self.adb/'modules/firetv_passthrough'
        old.mkdir(parents=True)
        switches = [line for line in defaults.splitlines() if line.startswith(('ENABLE_', 'HIDE_', 'DISABLE_', 'USB_'))]
        self.assertIn('HIDE_REMOTE_PROMPT=0', switches)
        expected = defaults
        previous = []
        for line in switches:
            flipped = line[:-1] + str(1 - int(line[-1]))
            previous.append(flipped)
            expected = expected.replace(line, flipped)
        (old/'config.sh').write_text('\n'.join(previous) + '\n')
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(cfg.read_text(), expected)
        # So is that the volume of a USB DAC has started low, what it was before, and that the remote was told of it.
        for name, text in (('usb-volume', ''), ('usb-volume-before', 'volume_music_usb_headset=15\n'), ('usb-remote', '')):
            self.assertFalse((self.module/name).exists())
            (old/name).write_text(text)
            # Each install starts with a fresh copy of the packaged config.
            cfg.write_text(defaults)
            self.assertEqual(self.install().returncode, 0)
            self.assertEqual((self.module/name).read_text(), text)

    def test_action_opens_app_only_on_cube(self):
        before = (self.module/'config.sh').read_bytes()
        command = 'am() { echo "am $*"; }; . "$MODPATH/action.sh"'
        result = self.run_shell(command)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), 'am start --user 0 -n net.signde.firetvav/.SettingsActivity')
        result = self.run_shell(command, TEST_DEVICE='karat')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn('am start', result.stdout)
        self.assertIn('only available on the Fire TV Cube 3', result.stdout)
        self.assertEqual((self.module/'config.sh').read_bytes(), before)

    def switch_mvc_off(self, **env):
        return self.run_shell('sh "$MODPATH/scripts/set-mvc.sh" "$MODPATH" 0', **env)

    def test_switch_mvc3d_off(self):
        (self.module/'config.sh').write_text('ENABLE_FEL=1\nENABLE_MVC3D=1\nENABLE_MVC3D_APP_DECODER=1\n')
        (self.module/'sepolicy.rule').write_text('type firetv_mvc3d_device file_type\n')
        result = self.switch_mvc_off()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('now OFF', result.stdout)
        self.assertIn('ENABLE_MVC3D=0', (self.module/'config.sh').read_text())
        self.assertFalse((self.module/'sepolicy.rule').exists())

    def test_switch_off_waits_for_a_running_loader(self):
        (self.module/'config.sh').write_text('ENABLE_FEL=1\nENABLE_MVC3D=1\nENABLE_MVC3D_APP_DECODER=1\n')
        stub = self.base/'stub'
        stub.mkdir()
        tries = self.base/'flock-tries'
        # the loader holds its lock for the first two tries (at boot it waits for the system), then is done
        (stub/'busybox').write_text(
            '#!/bin/sh\n'
            f'if [ "$1" = flock ]; then echo x >> "{tries}"; [ "$(wc -l < "{tries}")" -gt 2 ]; exit $?; fi\n'
            'exit 0\n')
        (stub/'busybox').chmod(0o755)
        result = self.switch_mvc_off(MAGISK_BUSYBOX=str(stub/'busybox'),
                                MVC3D_LOCK=str(self.base/'loader.lock'))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('now OFF', result.stdout)
        self.assertIn('Waiting for the helper to finish starting', result.stdout)
        self.assertEqual(len(tries.read_text().splitlines()), 3)
        self.assertIn('ENABLE_MVC3D=0', (self.module/'config.sh').read_text())
        # the lock taken, the check that unloads a helper the loader left loaded runs (none here)
        self.assertNotIn('still starting', result.stdout)
        # and the loader reads the setting at every step, so a waiting one stops early
        loader = (ROOT/'video/mvc3d-service.sh').read_text()
        self.assertIn('ENABLE_MVC3D', loader)
        self.assertIn('stop_requested && fail DISABLED\ninsmod', loader)

    def test_post_fs_data_does_nothing_with_mvc3d_off(self):
        (self.module/'post-fs-data.sh').write_bytes((ROOT/'post-fs-data.sh').read_bytes())
        (self.module/'config.sh').write_text('ENABLE_FEL=1\nENABLE_MVC3D=0\nENABLE_MVC3D_APP_DECODER=1\n')
        (self.module/'sepolicy.rule').write_text('type firetv_mvc3d_device file_type\n')
        stub = self.base/'stub'
        stub.mkdir()
        (stub/'magiskpolicy').write_text('#!/bin/sh\ntouch "$MODPATH/policy-called"\n')
        (stub/'magiskpolicy').chmod(0o755)
        result = self.run_shell('. "$MODPATH/post-fs-data.sh"', PATH=f'{stub}:{os.environ["PATH"]}')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse((self.module/'policy-called').exists())
        self.assertFalse((self.module/'video/mvc3d-policy.txt').exists())

    def test_post_fs_data_leaves_hires_path_alone(self):
        (self.module/'post-fs-data.sh').write_bytes((ROOT/'post-fs-data.sh').read_bytes())
        (self.module/'config.sh').write_text('ENABLE_FEL=1\nENABLE_MVC3D=0\nENABLE_NATIVE_RATE_PCM=1\n')
        result = self.run_shell('resetprop() { touch "$MODPATH/resetprop-called"; }\n. "$MODPATH/post-fs-data.sh"')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse((self.module/'resetprop-called').exists())

    def test_direct_usb_output_starts_early_and_its_volume_later(self):
        # Before the MVC part, which ends the script when it is off, and only its own failure is logged.
        (self.module/'post-fs-data.sh').write_bytes((ROOT/'post-fs-data.sh').read_bytes())
        (self.module/'config.sh').write_text('ENABLE_MVC3D=0\n')
        script = self.module/'scripts/usb-direct.sh'
        for code, logged in ((0, ''), (1, '-t FireTVAV Could not turn on direct USB output\n')):
            (self.base/'usb-start').unlink(missing_ok=True)
            script.write_text(f'usb_direct_start() {{ echo "$1" >> "{self.base}/usb-start"; return {code}; }}\n'
                              f'usb_direct_companion() {{ echo companion >> "{self.base}/usb-start"; }}\n')
            result = self.run_shell('log() { echo "$*"; }\n. "$MODPATH/post-fs-data.sh"')
            self.assertEqual((result.returncode, result.stdout), (0, logged), result.stderr)
            # The companion learns of it after that, also if it failed.
            self.assertEqual((self.base/'usb-start').read_text().split(), [str(self.module), 'companion'])
        # With the module's other workers, and it ends with them.
        script.write_text('usb_volume_run() { trap \'touch "$MODDIR/usb.exit"\' EXIT; trap "exit 0" TERM; touch "$1/usb.start"\n'
                          'while :; do sleep 0.05; done; }\n')
        (self.module/'video').mkdir()
        for name in ('video/service.sh', 'scripts/settings-watch.sh'):
            (self.module/name).write_text(':\n')
        # The two audio workers wait for it here, instead of for each other.
        for worker in ('dolby', 'dts'):
            (self.module/f'scripts/{worker}-service.sh').write_text(
                'i=0; while [ ! -f "$MODDIR/usb.start" ] && [ $i -lt 100 ]; do i=$((i+1)); sleep 0.05; done\n')
        (self.module/'customize.sh').write_bytes(self.installer_template)
        write_manifest(self.module)
        result = self.service()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue((self.module/'usb.start').exists())
        for _ in range(100):
            if (self.module/'usb.exit').exists():
                break
            time.sleep(0.05)
        self.assertTrue((self.module/'usb.exit').exists())

    def native_pcm(self, script, device='gazelle', setting=1, prop=None, usb=False):
        """Runs script after scripts/native-rate-pcm.sh, with highresaudio.enable kept in a file (None: absent).

        resetprop changes nothing and fails while the file $FAIL exists. usb: direct USB output is on since boot."""
        text = (ROOT/'scripts/native-rate-pcm.sh').read_text()
        policy = '/vendor/etc/usb_audio_policy_configuration.xml'
        self.assertEqual(text.count(policy), 1)
        (self.module/'scripts/native-rate-pcm.sh').write_text(text.replace(policy, str(self.base/'usb-policy')))
        (self.base/'usb-policy').write_text('<mixPort name="usb_device direct"/>' if usb else '<mixPort name="usb_device output"/>')
        (self.module/'config.sh').write_text(f'ENABLE_FEL=1\nENABLE_NATIVE_RATE_PCM={setting}\n')
        state = self.base/'state'
        shutil.rmtree(state, ignore_errors=True)
        state.mkdir()
        value = self.base/'prop'
        value.unlink(missing_ok=True)
        if prop is not None:
            value.write_text(prop)
        stubs = f'''
getprop() {{
    case "$1" in
        ro.product.device) echo {device} ;;
        highresaudio.enable) cat "{value}" 2>/dev/null; echo ;;
        '') echo '[ro.product.device]: [{device}]'
            [ ! -f "{value}" ] || echo "[highresaudio.enable]: [$(cat "{value}")]" ;;
    esac
}}
resetprop() {{
    echo "$*" >> "{self.base}/resetprop-calls"
    [ ! -f "$FAIL" ] || return 1
    case "$1 $2" in
        "-n highresaudio.enable") printf %s "$3" > "{value}" ;;
        "-d highresaudio.enable") rm -f "{value}" ;;
    esac
}}
. "$MODPATH/scripts/native-rate-pcm.sh"
M="$MODPATH"; S="{state}"; FAIL="{self.base}/resetprop-fails"
'''
        (self.base/'resetprop-calls').unlink(missing_ok=True)
        (self.base/'resetprop-fails').unlink(missing_ok=True)
        result = self.run_shell(stubs + script)
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = self.base/'resetprop-calls'
        return (result.stdout, value.read_text() if value.exists() else None,
                calls.read_text() if calls.exists() else '')

    READY = 'native_pcm_event "$M" "$S" \'{"kind":"ready","time":1}\'\n'
    GUARD = 'native_pcm_event "$M" "$S" \'{"kind":"hires-port-guard-installed","time":1}\'\n'

    def test_native_rate_pcm_only_after_the_guard(self):
        ready, guard = self.READY, self.GUARD
        # Ready without the guard: stays off.
        out, prop, calls = self.native_pcm(ready)
        self.assertIn('stays off', out)
        self.assertEqual((prop, calls), (None, ''))
        # Guard, then ready: on, with a record of what it was; the runtime's end deletes it again.
        out, prop, calls = self.native_pcm(guard + ready + 'cat "$S/native-pcm"\n')
        self.assertIn('Native-rate PCM on', out)
        self.assertIn('unset', out)
        self.assertEqual((prop, calls), ('1', '-n highresaudio.enable 1\n'))
        out, prop, calls = self.native_pcm(guard + ready + 'native_pcm_stop "$S"\n[ -f "$S/native-pcm" ] || echo cleared\n')
        self.assertIn('Native-rate PCM off', out)
        self.assertIn('cleared', out)
        self.assertEqual((prop, calls), (None, '-n highresaudio.enable 1\n-d highresaudio.enable\n'))
        # Already 1: left alone, also at the end.
        out, prop, calls = self.native_pcm(guard + ready + 'native_pcm_stop "$S"\n', prop='1')
        self.assertEqual((prop, calls), ('1', ''))
        # Switched off, or not a Cube 3: nothing.
        for device, setting in (('gazelle', 0), ('karat', 1)):
            out, prop, calls = self.native_pcm(guard + ready, device=device, setting=setting)
            self.assertEqual((out, prop, calls), ('', None, ''), (device, setting))

    def test_native_rate_pcm_with_direct_usb_only_after_both_guards(self):
        usb = 'native_pcm_event "$M" "$S" \'{"kind":"usb-direct-guard-installed","time":1,"volume":true}\'\n'
        skipped = 'native_pcm_event "$M" "$S" \'{"kind":"usb-direct-guard-skipped","reason":"x"}\'\n'
        for script, on in ((self.GUARD + self.READY, False), (usb + self.READY, False),
                           (self.GUARD + skipped + self.READY, False), (self.GUARD + usb + self.READY, True)):
            out, prop, calls = self.native_pcm(script, usb=True)
            self.assertIn('Native-rate PCM on' if on else 'stays off', out)
            self.assertEqual((prop, calls), ('1', '-n highresaudio.enable 1\n') if on else (None, ''))
        # Without direct USB output HDMI needs only its own guard.
        self.assertEqual(self.native_pcm(self.GUARD + skipped + self.READY)[1], '1')

    def test_native_rate_pcm_puts_back_the_value_it_found(self):
        script = self.GUARD + self.READY + 'native_pcm_stop "$S"\n[ -f "$S/native-pcm" ] || echo cleared\n'
        for before in ('0', 'false', 'true', ''):
            out, prop, calls = self.native_pcm(script, prop=before)
            self.assertIn('Native-rate PCM on', out)
            self.assertIn('cleared', out)
            self.assertEqual((prop, calls), (before, f'-n highresaudio.enable 1\n-n highresaudio.enable {before}\n'),
                             before)

    def test_native_rate_pcm_keeps_its_record_until_cleanup_works(self):
        script = (self.GUARD + self.READY +
                  'touch "$FAIL"\n'
                  'native_pcm_stop "$S" || echo failed\n'
                  '[ -f "$S/native-pcm" ] && echo "kept, now $(getprop highresaudio.enable)"\n'
                  'rm "$FAIL"\n' + self.READY +
                  'native_pcm_stop "$S" && [ ! -f "$S/native-pcm" ] && echo cleared\n')
        for before, undo in ((None, '-d highresaudio.enable'), ('0', '-n highresaudio.enable 0')):
            out, prop, calls = self.native_pcm(script, prop=before)
            self.assertIn("could not put highresaudio.enable back (now '1'); kept its record", out)
            self.assertIn('failed', out)
            self.assertIn('kept, now 1', out)
            self.assertEqual(out.count('Native-rate PCM on'), 2)
            self.assertIn('cleared', out)
            # The second ready keeps the first record, so the original value comes back.
            self.assertEqual((prop, calls), (before, f'-n highresaudio.enable 1\n{undo}\n'
                                                     f'-n highresaudio.enable 1\n{undo}\n'), before)
        # Setting it fails: nothing left to undo.
        out, prop, calls = self.native_pcm('touch "$FAIL"\n' + self.GUARD + self.READY +
                                           '[ -f "$S/native-pcm" ] || echo no-record\n', prop='0')
        self.assertIn('could not set highresaudio.enable', out)
        self.assertIn('no-record', out)
        self.assertEqual(prop, '0')

    def bridge(self, command='status', device='gazelle', setting=0, prop=None, runtime=(), companion=False,
               zygisk=1, mono=0, handoff=0, companion_files=(), pending=False, library=True, overlay=None,
               helper=None, saved=0, which='hdr10', levels=None, lines=(), vc1='unavailable',
               hdmi_input='unavailable', usb='none', before=None, unreadable='', extra_setting=False, chroma=None):
        """Runs scripts/settings-event.sh for one app request; returns the result, the native-rate fields of its state
        and both config files; self.handoff has the pair for the hi-res output of a paused app. runtime: files in the
        runtime's state folder (ready, hires-guard). handoff=None: a companion from before that setting. helper: the
        helper named by which (hdr10, dvblack, av1, hchroma or dvdcolor), 'off' (not loaded), 'broken' (does not load), 'failed' (did not at boot) or 'on'; saved: its
        setting; self.helper has its pair. levels: the Dolby Vision levels helper, the same way; self.levels has its
        pairs. lines: lines of config.sh. vc1 and hdmi_input: what scripts/vc1.sh and scripts/hdmi-input-rate.sh report;
        self.vc1 and self.hdmi_input have their pairs. usb: whether the
        USB drivers are known ones (known), and direct output is on since boot (on, line: as a line output); self.usb has
        the pairs for it and its volume, self.usb_volume what was saved for it. before: the saved volumes of a USB DAC
        before the module's first change. unreadable: Android's settings can't be read. chroma: the firmware's profile and
        the chroma helper: 'off', 'failed' or the options it runs with, with a + if it left out the color noise
        filter; self.chroma has the pairs for color position, the deinterlacing bypass for 4K and 1080p, and the filter."""
        setting_key = {'hdr10': 'ENABLE_FULL_HDR10_DEPTH', 'dvblack': 'ENABLE_DV_BLACK_LEVEL',
                       'av1': 'ENABLE_FULL_AV1_DEPTH', 'hchroma': 'ENABLE_HORIZONTAL_CHROMA', 'dvdcolor': 'ENABLE_DVD_COLOR'}[which]
        base = self.base/'bridge'
        shutil.rmtree(base, ignore_errors=True)
        modules, state, stubs = base/'adb/modules', base/'state', base/'bin'
        ftav, native = modules/'firetv_passthrough', modules/'firetv_native_pcm'
        for folder in (ftav/'scripts', ftav/'video', state, stubs):
            folder.mkdir(parents=True)
        script = (ROOT/'scripts/settings-event.sh').read_text()
        for device_path, stub in (('/system/bin/content', stubs/'content'), ('/data/adb/magisk/magisk', stubs/'magisk'),
                                  ('/dev/firetv_dtshd', state), ('/dev/firetv-av-ssm.state', base/'overlay'),
                                  ('/data/adb/magisk/busybox', stubs/'busybox'),
                                  (f'/sys/module/ftav_{which}/parameters', base/'helper'),
                                  ('/sys/module/ftav_dvlevels/parameters', base/'levels')):
            assert device_path in script, device_path
            script = script.replace(device_path, str(stub))
        if extra_setting:
            # Simulate a new setting inserted before the PCM controls.
            start = 'state="$state,${ENABLE_NATIVE_RATE_PCM:-0}'
            self.assertIn(start, script)
            script = script.replace(start, 'state="$state,1,future"\n' + start)
        for old, new in (('-c /dev/ftav_chroma', f'-f {base}/node'), ('/dev/ftav_chroma', f'{base}/node'),
                         ('/sys/module/ftav_chroma/parameters/options', f'{base}/options')):
            assert old in script, old
            script = script.replace(old, new)
        (ftav/'scripts/settings-event.sh').write_text(script)
        config = (ROOT/'config.sh').read_text().replace('ENABLE_NATIVE_RATE_PCM=0', f'ENABLE_NATIVE_RATE_PCM={setting}')
        if overlay is not None:
            config = config.replace('ENABLE_AUDIO_OVERLAY=0', 'ENABLE_AUDIO_OVERLAY=1')
            (base/'overlay').write_text(overlay)
        self.assertEqual(config.count(f'\n{setting_key}=0\n'), 1)
        config = config.replace(f'\n{setting_key}=0\n', f'\n{setting_key}={saved}\n')
        for line in lines:
            key = line.split('=')[0]
            self.assertEqual(len(re.findall(rf'(?m)^{key}=.*$', config)), 1, key)
            config = re.sub(rf'(?m)^{key}=.*$', line, config)
        (ftav/'config.sh').write_text(config)
        policy = {'on': '"usb_device direct"', 'line': '"usb_device direct"<!-- line output -->'}.get(usb, '')
        (base/'usb-policy').write_text(f'<mixPort name={policy}/>')
        direct = (ROOT/'scripts/usb-direct.sh').read_text()
        self.assertEqual(direct.count('USB_POLICY=/vendor/etc/usb_audio_policy_configuration.xml\n'), 1)
        (ftav/'scripts/usb-direct.sh').write_text(direct.replace(
            'USB_POLICY=/vendor/etc/usb_audio_policy_configuration.xml', f'USB_POLICY={base}/usb-policy') +
            f'usb_direct_known() {{ [ {usb} = known ]; }}\n')
        (ftav/'usb-volume').touch()
        if before is not None:
            (ftav/'usb-volume-before').write_text(before)
        (ftav/'scripts/remote-prompt.sh').write_text('remote_property=test.remote\nremote_apply() { :; }\n')
        (ftav/'video/verify-device.sh').write_text(
            'verify_video_device() { return 1; }\n' if helper is None and levels is None and chroma is None else
            f'verify_video_device() {{ FEL_PROFILE={chroma[0] if chroma else "test"}; return 0; }}\n')
        if chroma is not None:
            (ftav/'video/chroma'/chroma[0]).mkdir(parents=True)
            (ftav/'video/chroma'/chroma[0]/'ftav_chroma.ko').touch()
            if chroma[1] == 'failed':
                (ftav/'video/chroma.failed').touch()
            elif chroma[1] != 'off':
                (base/'node').touch()
                (base/'node').chmod(0o222)
                (base/'options').write_text(chroma[1].rstrip('+') + '\n')
                if chroma[1].endswith('+'):
                    (ftav/'video/chroma-filter.failed').touch()
        if helper is not None:
            (ftav/'video'/which/'test').mkdir(parents=True)
            (ftav/'video'/which/'test'/f'ftav_{which}.ko').touch()
            (ftav/'scripts'/f'{which}.sh').write_text(
                f'. "$1/config.sh"\n[ "${setting_key}" = 1 ] || exit 0\n' +
                ('exit 1\n' if helper == 'broken' else 'mkdir "$BASE/helper"\necho Y > "$BASE/helper/enabled"\n'))
            if helper == 'failed':
                (ftav/'video'/f'{which}.failed').touch()
            if helper == 'on':
                (base/'helper').mkdir()
                (base/'helper/enabled').write_text('Y\n')
        self.parameters = base/'levels'
        if levels is not None:
            (ftav/'video/dvlevels/test').mkdir(parents=True)
            (ftav/'video/dvlevels/test/ftav_dvlevels.ko').touch()
            (ftav/'scripts/dv-levels.sh').write_text(
                '. "$1/config.sh"\n[ "$ENABLE_DV_FILM_LEVELS" = 1 ] || exit 0\n' +
                ('exit 1\n' if levels == 'broken' else 'mkdir "$BASE/levels"\necho Y > "$BASE/levels/enabled"\n'))
            if levels == 'failed':
                (ftav/'video/dv-levels.failed').touch()
            if levels == 'on':
                self.parameters.mkdir()
                for name in ('enabled', 'level5', 'level5_osd', 'level5_subt', 'level5_cropped', 'level6'):
                    (self.parameters/name).write_text('Y\n')
        shutil.copyfile(ROOT/'scripts/picture.sh', ftav/'scripts/picture.sh')
        (ftav/'scripts/vc1.sh').write_text(f'[ "$2" = status ] && echo {vc1}\n')
        (ftav/'vc1').mkdir()
        (ftav/'vc1/failed').touch()
        (ftav/'scripts/hdmi-input-rate.sh').write_text(f'[ "$2" = status ] && echo {hdmi_input}\n')
        (ftav/'hdmi-input-rate.failed').touch()
        for name in runtime:
            (state/name).touch()
        if companion:
            native.mkdir()
            if library:
                (native/'zygisk').mkdir()
                (native/'zygisk/armeabi-v7a.so').write_bytes(b'test-library')
            (native/'module.prop').write_text('id=firetv_native_pcm\n')
            (native/'config.sh').write_text((MODULES/'native-pcm/config.sh').read_text().replace(
                'MONO_MOVIE_CENTER=0', f'MONO_MOVIE_CENTER={mono}').replace(
                'HIRES_HANDOFF=0\n', '' if handoff is None else f'HIRES_HANDOFF={handoff}\n'))
            for name in companion_files:
                (native/name).touch()
        if pending:
            (base/'adb/modules_update/firetv_native_pcm').mkdir(parents=True)
            (base/'adb/modules_update/firetv_native_pcm/module.prop').write_text('id=firetv_native_pcm\n')
        value = 'cat "$BASE/prop"' if prop is not None else ':'
        if prop is not None:
            (base/'prop').write_text(prop)
        for name, body in (
                ('getprop', f'case "$1" in ro.product.device) echo {device} ;; highresaudio.enable) {value} ;; esac'),
                ('content', 'case "$*" in *"--method request"*) '
                            'echo "Result: Bundle[{value=12345678-1234-1234-1234-123456789abc:$COMMAND}]" ;; '
                            '*"--method result"*) echo "$9" > "$BASE/result"; '
                            'echo "${10} ${11}" > "$BASE/extra" ;; esac'),
                ('busybox', 'exit 0'),
                ('settings', '''case "$1" in
    get) [ -z "$UNREADABLE" ] || exit 0
        cat "$BASE/$3" 2>/dev/null || echo null; exit 0 ;;
    put) echo "$4" > "$BASE/$3" ;;
    delete) echo null > "$BASE/$3" ;;
esac
echo "$*" >> "$BASE/settings"'''),
                ('dumpsys', 'echo "- STREAM_MUSIC:"; echo "   Devices: hdmi"'), ('am', ':'),
                ('magisk', f'echo value={zygisk}')):
            (stubs/name).write_text('#!/bin/sh\n' + body + '\n')
            (stubs/name).chmod(0o755)
        run = subprocess.run(['sh', str(ftav/'scripts/settings-event.sh'), 'x', 'x', 'module-request'],
                             env={**os.environ, 'PATH': f'{stubs}:{os.environ["PATH"]}', 'BASE': str(base),
                                  'COMMAND': command, 'UNREADABLE': unreadable}, capture_output=True, text=True, timeout=10)
        self.assertEqual(run.returncode, 0, run.stderr)
        fields = (base/'result').read_text().strip().split(':', 1)[1].split(',')
        self.update_extra = (base/'extra').read_text().strip()
        if extra_setting:
            self.assertEqual(fields[15:17], ['1', 'future'])
            del fields[15:17]
        # The app reads 30 pairs: MVC, AC-4, remote, four filters, PCM, mono, handoff, overlay, chroma position,
        # deinterlacing bypass, HDR10 helper, Dolby Vision brightness helper, Dolby Vision levels, level 5,
        # its menu and subtitle options, cropped video, level 6, VC-1, direct USB output, its volume control, the HDMI
        # input's rate, deinterlacing bypass for 1080p, full AV1 bit depth, the horizontal chroma position, the 4K color noise
        # filter and the DVD color conversion.
        self.assertEqual(len(fields), 61)
        pairs = {'hdr10': tuple(fields[27:29]), 'dvblack': tuple(fields[29:31]), 'av1': tuple(fields[53:55]),
                 'hchroma': tuple(fields[55:57]),
                 'dvdcolor': tuple(fields[59:61])}
        self.helper = pairs.pop(which)
        self.assertEqual(set(pairs.values()), {('0', 'unavailable')})
        self.levels = tuple(zip(fields[31:43:2], fields[32:43:2]))
        self.state = ','.join(fields)
        self.vc1 = tuple(fields[43:45])
        self.vc1_failed = (ftav/'vc1/failed').exists()
        self.usb = (tuple(fields[45:47]), tuple(fields[47:49]))
        self.hdmi_input = tuple(fields[49:51])
        self.hdmi_input_failed = (ftav/'hdmi-input-rate.failed').exists()
        self.chroma = (tuple(fields[23:25]), tuple(fields[25:27]), tuple(fields[51:53]), tuple(fields[57:59]))
        self.usb_volume = (base/'settings').read_text().splitlines() if (base/'settings').exists() else None
        self.assertEqual((ftav/'usb-volume').exists(), self.usb_volume is None)
        self.assertEqual(fields[7:15], ['0', 'unavailable'] * 4)
        self.handoff = tuple(fields[19:21])
        self.assertEqual(fields[21:23], {'overlay1': ['1', 'starting'], 'overlay0': ['0', 'off']}.get(
            command, ['1', overlay] if overlay is not None else ['0', 'off']))
        return (fields[0], tuple(fields[15:19]), (ftav/'config.sh').read_text(),
                (native/'config.sh').read_text() if companion else None)

    def test_update_mode_independent_of_settings(self):
        # Update installed and enabled companions even when PCM or Zygisk is off.
        for extra in (False, True):
            for expected, options in (
                    ('single', {}),
                    ('single', dict(companion=True, companion_files=('disable',))),
                    ('pair', dict(companion=True, zygisk=0)),
                    ('pair', dict(companion=True, setting=0)),
                    ('pair', dict(companion=True, setting=1, companion_files=('active',)))):
                with self.subTest(extra=extra, options=options):
                    self.bridge(extra_setting=extra, **options)
                    self.assertEqual(self.update_extra, '--extra updateMode:s:' + expected)

    def test_settings_bridge_hdr10(self):
        # Status: the saved choice, and whether the helper is at work.
        for helper, saved, actual in ((None, 0, 'unavailable'), ('off', 0, '0'), ('off', 1, '0'), ('failed', 1, 'failed'),
                                      ('on', 1, '1')):
            result, *_ = self.bridge(helper=helper, saved=saved)
            self.assertEqual((result, self.helper), ('ok', (str(saved), actual)), (helper, saved))
        # The switch loads the helper or wakes the loaded one, and changes only its own line.
        main = (ROOT/'config.sh').read_text()
        for helper, saved, command, result, actual in (
                ('off', 0, 'hdrbits1', 'ok', '1'), ('failed', 1, 'hdrbits1', 'ok', '1'), ('broken', 0, 'hdrbits1', 'failed', 'failed'),
                ('on', 1, 'hdrbits0', 'ok', '0'), ('on', 0, 'hdrbits1', 'ok', '1'), ('off', 1, 'hdrbits0', 'ok', '0')):
            got, _, config, _ = self.bridge(command, helper=helper, saved=saved)
            self.assertEqual((got, self.helper), (result, (command[-1], actual)), (helper, command))
            self.assertEqual(config, re.sub('(?m)^ENABLE_FULL_HDR10_DEPTH=.$', 'ENABLE_FULL_HDR10_DEPTH=' + command[-1], main))

    def test_settings_bridge_deinterlacing_bypass(self):
        # Saved choice and what the helper runs with, for color position, 4K, 1080p and the color noise filter.
        # The last two are for PS7718 only.
        keys = ('ENABLE_CHROMA_POSITION', 'ENABLE_PROGRESSIVE_BYPASS', 'ENABLE_PROGRESSIVE_BYPASS_1080P',
                'ENABLE_COLOR_FILTER_BYPASS')
        for profile, helper, saved, actual in (
                ('ps7718', 'off', '0000', '0000'), ('ps7718', 'off', '0011', '0000'), ('ps7718', '8', '0010', '0010'),
                ('ps7718', '11', '1110', '1110'), ('ps7718', '27', '1111', '1111'), ('ps7718', '3', '1111', '1100'),
                ('ps7718', '2', '0100', '0100'), ('ps7718', '1', '1000', '1000'), ('ps7718', '9', '1010', '1010'),
                ('ps7718', '16', '0001', '0001'), ('ps7718', '18', '0101', '0101'), ('ps7718', 'failed', '0010', 'ffff'),
                ('ps7718', '3+', '1101', '110f'), ('ps7717', '3', '1111', '11uu'), ('ps7717', 'off', '0011', '00uu'),
                ('ps7717', 'failed', '1100', 'ffuu')):
            result, *_ = self.bridge(chroma=(profile, helper), lines=[f'{key}={value}' for key, value in zip(keys, saved)])
            words = {'f': 'failed', 'u': 'unavailable'}
            self.assertEqual((result, self.chroma), ('ok', tuple((a, words.get(b, b)) for a, b in zip(saved, actual))),
                             (profile, helper, saved))
        # Each switch changes only its own line, and the picture defaults switch all four off.
        main = (ROOT/'config.sh').read_text()
        for command, key in (('chroma', keys[0]), ('skipdi', keys[1]), ('skiphd', keys[2]), ('skipcnf', keys[3])):
            for value in '10':
                got, _, config, _ = self.bridge(command + value, chroma=('ps7718', 'off'), lines=[f'{key}={1 - int(value)}'])
                self.assertEqual((got, config), ('ok', re.sub(f'(?m)^{key}=.$', f'{key}={value}', main)), command)
        got, _, config, _ = self.bridge('defaults', chroma=('ps7718', '27'), lines=[f'{key}=1' for key in keys])
        self.assertEqual((got, config), ('ok', main))

    def test_chroma_helper_options(self):
        script = (ROOT/'scripts/chroma.sh').read_text()
        self.assertEqual(script.count('# Reuse the existing player device policy'), 1)
        script = script.split('# Reuse the existing player device policy')[0] + 'echo "$options"\n'
        module = self.base/'chroma-options'
        (module/'video').mkdir(parents=True)
        (module/'chroma.sh').write_text(script)
        for profile in ('ps7718', 'ps7717'):
            (module/'video/verify-device.sh').write_text(f'verify_video_device() {{ FEL_PROFILE={profile}; }}\n')
            for position in (0, 1):
                for uhd in (0, 1):
                    for hd, noise in ((0, 0), (1, 0), (None, None), (0, 1), (1, 1)):
                        (module/'config.sh').write_text(
                            f'ENABLE_CHROMA_POSITION={position}\nENABLE_PROGRESSIVE_BYPASS={uhd}\n' +
                            ('' if hd is None else f'ENABLE_PROGRESSIVE_BYPASS_1080P={hd}\nENABLE_COLOR_FILTER_BYPASS={noise}\n'))
                        run = subprocess.run(['sh', str(module/'chroma.sh'), str(module)], capture_output=True, text=True, timeout=10)
                        options = position + 2 * uhd + (8 * (hd or 0) + 16 * (noise or 0) if profile == 'ps7718' else 0)
                        self.assertEqual((run.returncode, run.stdout, run.stderr), (0, f'{options}\n' if options else '', ''),
                                         (profile, position, uhd, hd, noise))

    def test_chroma_helper_leaves_out_the_filter(self):
        # The helper starts without the color noise filter on a kernel it does not know: the menu has to say so.
        script = (ROOT/'scripts/chroma.sh').read_text()
        start, rest = script.split('insmod ')
        line = rest[rest.index('\n[ $((options'):rest.index('for attempt in')]
        live = self.base/'live'
        for asked, runs, left_out in ((16, 16, False), (18, 2, True), (3, 3, False), (27, 27, False), (27, 11, True)):
            (self.base/'video').mkdir(exist_ok=True)
            mark = self.base/'video/chroma-filter.failed'
            mark.unlink(missing_ok=True)
            live.write_text(f'{runs}\n')
            subprocess.run(['sh', '-c', f'options={asked}; MODDIR={self.base}\n' +
                            line.replace('/sys/module/ftav_chroma/parameters/options', str(live))], check=True, timeout=10)
            self.assertEqual(mark.exists(), left_out, (asked, runs))

    def test_settings_bridge_dvblack(self):
        # Status: the saved choice, and whether the helper is at work.
        for helper, saved, actual in ((None, 0, 'unavailable'), ('off', 0, '0'), ('off', 1, '0'), ('failed', 1, 'failed'),
                                      ('on', 1, '1')):
            result, *_ = self.bridge(helper=helper, saved=saved, which='dvblack')
            self.assertEqual((result, self.helper), ('ok', (str(saved), actual)), (helper, saved))
        # The switch loads the helper or wakes the loaded one, and changes only its own line.
        main = (ROOT/'config.sh').read_text()
        for helper, saved, command, result, actual in (
                ('off', 0, 'dvblack1', 'ok', '1'), ('failed', 1, 'dvblack1', 'ok', '1'), ('broken', 0, 'dvblack1', 'failed', 'failed'),
                ('on', 1, 'dvblack0', 'ok', '0'), ('on', 0, 'dvblack1', 'ok', '1'), ('off', 1, 'dvblack0', 'ok', '0')):
            got, _, config, _ = self.bridge(command, helper=helper, saved=saved, which='dvblack')
            self.assertEqual((got, self.helper), (result, (command[-1], actual)), (helper, command))
            self.assertEqual(config, re.sub('(?m)^ENABLE_DV_BLACK_LEVEL=.$', 'ENABLE_DV_BLACK_LEVEL=' + command[-1], main))

    def test_settings_bridge_av1(self):
        # Status: the saved choice, and whether the helper is at work.
        for helper, saved, actual in ((None, 0, 'unavailable'), ('off', 0, '0'), ('off', 1, '0'), ('failed', 1, 'failed'),
                                      ('on', 1, '1')):
            result, *_ = self.bridge(helper=helper, saved=saved, which='av1')
            self.assertEqual((result, self.helper), ('ok', (str(saved), actual)), (helper, saved))
        # The switch loads the helper or wakes the loaded one, and changes only its own line.
        main = (ROOT/'config.sh').read_text()
        for helper, saved, command, result, actual in (
                ('off', 0, 'avbits1', 'ok', '1'), ('failed', 1, 'avbits1', 'ok', '1'), ('broken', 0, 'avbits1', 'failed', 'failed'),
                ('on', 1, 'avbits0', 'ok', '0'), ('on', 0, 'avbits1', 'ok', '1'), ('off', 1, 'avbits0', 'ok', '0')):
            got, _, config, _ = self.bridge(command, helper=helper, saved=saved, which='av1')
            self.assertEqual((got, self.helper), (result, (command[-1], actual)), (helper, command))
            self.assertEqual(config, re.sub('(?m)^ENABLE_FULL_AV1_DEPTH=.$', 'ENABLE_FULL_AV1_DEPTH=' + command[-1], main))

    def test_settings_bridge_horizontal_chroma(self):
        # Status: the saved choice, and whether the helper is at work.
        for helper, saved, actual in ((None, 0, 'unavailable'), ('off', 0, '0'), ('off', 1, '0'), ('failed', 1, 'failed'),
                                      ('on', 1, '1')):
            result, *_ = self.bridge(helper=helper, saved=saved, which='hchroma')
            self.assertEqual((result, self.helper), ('ok', (str(saved), actual)), (helper, saved))
        # The switch loads the helper or wakes the loaded one, and changes only its own line.
        main = (ROOT/'config.sh').read_text()
        for helper, saved, command, result, actual in (
                ('off', 0, 'hchroma1', 'ok', '1'), ('failed', 1, 'hchroma1', 'ok', '1'), ('broken', 0, 'hchroma1', 'failed', 'failed'),
                ('on', 1, 'hchroma0', 'ok', '0'), ('on', 0, 'hchroma1', 'ok', '1'), ('off', 1, 'hchroma0', 'ok', '0')):
            got, _, config, _ = self.bridge(command, helper=helper, saved=saved, which='hchroma')
            self.assertEqual((got, self.helper), (result, (command[-1], actual)), (helper, command))
            self.assertEqual(config, re.sub('(?m)^ENABLE_HORIZONTAL_CHROMA=.$', 'ENABLE_HORIZONTAL_CHROMA=' + command[-1], main))
        # "Restore picture defaults" turns it off, whether the helper is loaded or not.
        for helper in ('on', 'off'):
            got, _, config, _ = self.bridge('defaults', helper=helper, saved=1, which='hchroma',
                                            lines=['ENABLE_CHROMA_POSITION=1', 'ENABLE_PROGRESSIVE_BYPASS=1'])
            self.assertEqual((got, self.helper, config), ('ok', ('0', '0'), main), helper)

    def test_settings_bridge_dvd_color(self):
        # Status: the saved choice, and whether the helper is at work.
        for helper, saved, actual in ((None, 0, 'unavailable'), ('off', 0, '0'), ('off', 1, '0'), ('failed', 1, 'failed'),
                                      ('on', 1, '1')):
            result, *_ = self.bridge(helper=helper, saved=saved, which='dvdcolor')
            self.assertEqual((result, self.helper), ('ok', (str(saved), actual)), (helper, saved))
        # The switch loads the helper or wakes the loaded one, and changes only its own line.
        main = (ROOT/'config.sh').read_text()
        for helper, saved, command, result, actual in (
                ('off', 0, 'dvdcolor1', 'ok', '1'), ('failed', 1, 'dvdcolor1', 'ok', '1'), ('broken', 0, 'dvdcolor1', 'failed', 'failed'),
                ('on', 1, 'dvdcolor0', 'ok', '0'), ('on', 0, 'dvdcolor1', 'ok', '1'), ('off', 1, 'dvdcolor0', 'ok', '0')):
            got, _, config, _ = self.bridge(command, helper=helper, saved=saved, which='dvdcolor')
            self.assertEqual((got, self.helper), (result, (command[-1], actual)), (helper, command))
            self.assertEqual(config, re.sub('(?m)^ENABLE_DVD_COLOR=.$', 'ENABLE_DVD_COLOR=' + command[-1], main))
        # "Restore picture defaults" turns it off, whether the helper is loaded or not.
        for helper in ('on', 'off'):
            got, _, config, _ = self.bridge('defaults', helper=helper, saved=1, which='dvdcolor',
                                            lines=['ENABLE_CHROMA_POSITION=1', 'ENABLE_PROGRESSIVE_BYPASS=1'])
            self.assertEqual((got, self.helper, config), ('ok', ('0', '0'), main), helper)

    def test_settings_bridge_dolby_vision_levels(self):
        def expect(*actual_then_saved, option='saved'):
            actual, *saved = actual_then_saved
            return ((str(saved[0]), actual),) + tuple((str(value), option) for value in saved[1:])
        on = 'ENABLE_DV_FILM_LEVELS=1'
        # (helper, saved lines, result: status of the helper, then saved levels, level 5, menus, subtitles, cropped video, level 6)
        for levels, saved, expected in (
                (None, (), expect('unavailable', 0, 1, 1, 1, 1, 0, option='unavailable')),
                ('off', (), expect('0', 0, 1, 1, 1, 1, 0)),
                ('off', (on,), expect('0', 1, 1, 1, 1, 1, 0)),
                ('failed', (on,), expect('failed', 1, 1, 1, 1, 1, 0)),
                ('on', (on, 'ENABLE_DV_LEVEL5=0', 'ENABLE_DV_LEVEL5_SUBTITLE_ZERO=0', 'ENABLE_DV_LEVEL6=1'), expect('1', 1, 0, 1, 0, 1, 1))):
            result, *_ = self.bridge(levels=levels, lines=saved)
            self.assertEqual((result, self.levels), ('ok', expected), (levels, saved))
        main = (ROOT/'config.sh').read_text()
        # The main switch loads the helper, or wakes the loaded one.
        for levels, result, actual in (('off', 'ok', '1'), ('failed', 'ok', '1'), ('broken', 'failed', 'failed')):
            got, _, config, _ = self.bridge('dvl1', levels=levels)
            self.assertEqual((got, self.levels[0]), (result, ('1', actual)), levels)
            self.assertEqual(config, main.replace('ENABLE_DV_FILM_LEVELS=0', on))
        # Each option edits only its own line and reaches the loaded helper at once.
        for command, key, parameter in (('dvl', 'ENABLE_DV_FILM_LEVELS', 'enabled'), ('dvbars', 'ENABLE_DV_LEVEL5', 'level5'),
                                        ('dvmenu', 'ENABLE_DV_LEVEL5_MENU_ZERO', 'level5_osd'),
                                        ('dvsubs', 'ENABLE_DV_LEVEL5_SUBTITLE_ZERO', 'level5_subt'),
                                        ('dvcrop', 'ENABLE_DV_LEVEL5_CROPPED', 'level5_cropped'),
                                        ('dvsix', 'ENABLE_DV_LEVEL6', 'level6')):
            for value in '01':
                got, _, config, _ = self.bridge(command + value, levels='on')
                self.assertEqual((got, config), ('ok', re.sub(rf'(?m)^{key}=.$', f'{key}={value}', main)))
                self.assertEqual({path.name: path.read_text().strip() for path in self.parameters.iterdir()},
                                 {name: value if name == parameter else 'Y' for name in
                                  ('enabled', 'level5', 'level5_osd', 'level5_subt', 'level5_cropped', 'level6')})

    def test_settings_bridge_overlay_and_pcm(self):
        both = dict(setting=1, prop='1', companion=True, companion_files=('active',), mono=1)
        for command, overlay in (('overlay1', None), ('overlay0', 'active'), ('status', 'waiting'),
                                 ('status', 'active'), ('status', 'failed')):
            result, fields, config, native = self.bridge(command, overlay=overlay, **both)
            self.assertEqual((result, fields), ('ok', ('1', '1', '1', 'enabled')))
            self.assertIn('ENABLE_NATIVE_RATE_PCM=1', config)
            self.assertIn('MONO_MOVIE_CENTER=1', native)
            self.assertIn('ENABLE_AUDIO_OVERLAY=' + ('0' if command == 'overlay0' else '1'), config)
        for command in ('pcm0', 'mono0'):
            result, _, config, _ = self.bridge(command, overlay='active', **both)
            self.assertEqual(result, 'ok')
            self.assertIn('ENABLE_AUDIO_OVERLAY=1', config)

    def test_settings_bridge_native_rate_pcm(self):
        # (saved native-rate, its status, saved mono, companion status)
        cases = (
            (dict(device='karat'), ('0', 'unavailable', '0', 'unavailable')),
            (dict(), ('0', '0', '0', 'none')),
            (dict(setting=1), ('1', 'starting', '0', 'none')),
            (dict(setting=1, runtime=('ready',)), ('1', 'noguard', '0', 'none')),
            (dict(setting=1, runtime=('ready', 'hires-guard')), ('1', '0', '0', 'none')),
            (dict(setting=1, prop='1', runtime=('ready', 'hires-guard')), ('1', '1', '0', 'none')),
            (dict(prop='1'), ('0', '1', '0', 'none')),
            (dict(setting=1, prop='1', pending=True), ('1', '1', '0', 'pending')),
            (dict(setting=1, prop='1', companion=True, zygisk=0), ('1', '1', '0', 'nozygisk')),
            (dict(setting=1, prop='1', companion=True), ('1', '1', '0', 'off')),
            (dict(setting=1, prop='1', companion=True, companion_files=('active',), mono=1), ('1', '1', '1', 'enabled')),
            (dict(setting=1, prop='1', companion=True, companion_files=('active',), library=False),
             ('1', '1', '0', 'none')),
            (dict(setting=1, prop='1', companion=True, companion_files=('active', 'disable')), ('1', '1', '0', 'none')),
            (dict(setting=1, prop='1', companion=True, companion_files=('active', 'remove')), ('1', '1', '0', 'none')),
        )
        for options, expected in cases:
            result, fields, _, _ = self.bridge(**options)
            self.assertEqual((result, fields), ('ok', expected), options)
        # Each switch edits only its own line, in its own module's config.
        main = (ROOT/'config.sh').read_text()
        companion = (MODULES/'native-pcm/config.sh').read_text()
        result, fields, config, native = self.bridge('pcm1', companion=True, companion_files=('active',))
        self.assertEqual((result, fields[0]), ('ok', '1'))
        self.assertEqual(config, main.replace('ENABLE_NATIVE_RATE_PCM=0', 'ENABLE_NATIVE_RATE_PCM=1'))
        self.assertEqual(native, companion)
        result, fields, config, native = self.bridge('mono1', setting=1, companion=True, companion_files=('active',))
        self.assertEqual((result, fields[2]), ('ok', '1'))
        self.assertEqual(native, companion.replace('MONO_MOVIE_CENTER=0', 'MONO_MOVIE_CENTER=1'))
        self.assertEqual(config, main.replace('ENABLE_NATIVE_RATE_PCM=0', 'ENABLE_NATIVE_RATE_PCM=1'))
        result, fields, _, native = self.bridge('mono0', companion=True, mono=1)
        self.assertEqual((result, fields[2], native), ('ok', '0', companion))
        # Without the companion there is no mono setting to change.
        result, fields, _, _ = self.bridge('mono1', setting=1)
        self.assertEqual((result, fields[2:]), ('failed', ('0', 'none')))

    def test_settings_bridge_direct_usb(self):
        low = [f'put system volume_music_usb_{kind} 4' for kind in ('headset', 'device')]
        before = 'volume_music_usb_headset=12\nvolume_music_usb_device=null\n'
        back = ['put system volume_music_usb_headset 12', 'delete system volume_music_usb_device']
        on, line = 'ENABLE_USB_DIRECT=1', 'USB_VOLUME_CONTROL=0'
        ready = dict(setting=1, prop='1', runtime=('ready', 'hires-guard', 'usb-guard'), companion=True,
                     companion_files=('active', 'usb-direct'))
        cases = (  # request, options: saved and status of direct output and of its volume control, saved volume
            ('status', dict(), (('0', 'unavailable'), ('1', 'unavailable')), None),
            ('status', dict(usb='known'), (('0', '0'), ('1', '1')), None),
            ('status', dict(ready, lines=(on,), usb='on'), (('1', '1'), ('1', '1')), None),
            ('status', dict(ready, lines=(on, line), usb='line'), (('1', '1'), ('0', '0')), None),
            ('status', dict(ready, lines=(on,), usb='on', runtime=('ready',)), (('1', 'noguard'), ('1', '1')), None),
            ('status', dict(ready, lines=(on,), usb='on', runtime=()), (('1', 'starting'), ('1', '1')), None),
            # The runtime has ended for good: its files are still there, but the hi-res path is off.
            ('status', dict(ready, lines=(on,), usb='on', prop=''), (('1', '0'), ('1', '1')), None),
            # Without the companion, one that is off, or one from before direct USB output, most tracks use the mixer.
            ('status', dict(ready, lines=(on,), usb='on', companion=False), (('1', 'nocompanion'), ('1', '1')), None),
            ('status', dict(ready, lines=(on,), usb='on', zygisk=0), (('1', 'nocompanion'), ('1', '1')), None),
            ('status', dict(ready, lines=(on,), usb='on', companion_files=('active',)), (('1', 'nocompanion'), ('1', '1')), None),
            ('status', dict(ready, lines=(on,), usb='on', companion_files=('usb-direct',)), (('1', 'nocompanion'), ('1', '1')), None),
            ('status', dict(ready, lines=(on,), usb='on', companion_files=('active', 'usb-direct', 'disable')),
             (('1', 'nocompanion'), ('1', '1')), None),
            ('status', dict(ready, lines=(on,), usb='on', handoff=None), (('1', '1'), ('1', '1')), None),
            # Each is as before until the next boot, which starts with the saved volume: low, or as it was before.
            ('usb1', dict(ready, usb='known'), (('1', '0'), ('1', '1')), low),
            ('usb1', dict(ready, lines=(line,), usb='known'), (('1', '0'), ('0', '0')), low),
            ('usb0', dict(ready, lines=(on, line), usb='line', before=before), (('0', '1'), ('0', '0')), back),
            ('usb0', dict(ready, lines=(on, line), usb='line'), (('0', '1'), ('0', '0')), None),
            ('usbvol0', dict(ready, lines=(on,), usb='on', before=before), (('1', '1'), ('0', '1')), low),
            ('usbvol1', dict(ready, lines=(on, line), usb='line'), (('1', '1'), ('1', '0')), low),
            ('pcm0', dict(ready, lines=(on, line), usb='line', before=before), (('1', '1'), ('0', '0')), back),
            ('pcm1', dict(lines=(on, line), usb='known'), (('1', '0'), ('0', '0')), low),
            ('pcm1', dict(usb='known'), (('0', '0'), ('1', '1')), None),
        )
        for command, options, usb, saved in cases:
            result, _, _, _ = self.bridge(command, **options)
            self.assertEqual((result, self.usb, self.usb_volume), ('ok', usb, saved), (command, options))
        # If the volumes can't be recorded, nothing changes, and the app shows the setting as it was.
        for command, options, usb in (('usb1', dict(ready, usb='known'), (('0', '0'), ('1', '1'))),
                                      ('usbvol0', dict(ready, lines=(on,), usb='on'), (('1', '1'), ('1', '1'))),
                                      ('pcm1', dict(lines=(on,), usb='known'), (('1', '0'), ('1', '1')))):
            result, _, module, _ = self.bridge(command, unreadable='1', **options)
            self.assertEqual((result, self.usb, self.usb_volume), ('failed', usb, None), command)
            self.assertIn(f'ENABLE_NATIVE_RATE_PCM={0 if command == "pcm1" else 1}\n', module)

    def test_settings_bridge_hires_handoff(self):
        on = dict(setting=1, prop='1', companion=True, companion_files=('active',))
        # (saved, status): the companion's status, or outdated for one from before the setting.
        cases = (
            (dict(device='karat'), ('0', 'unavailable')),
            (dict(setting=1, prop='1'), ('0', 'none')),
            (dict(setting=1, prop='1', pending=True), ('0', 'pending')),
            (dict(on), ('0', 'enabled')),
            (dict(on, handoff=1), ('1', 'enabled')),
            (dict(on, handoff=1, zygisk=0), ('1', 'nozygisk')),
            (dict(on, handoff=1, companion_files=()), ('1', 'off')),
            (dict(on, handoff=1, companion_files=('active', 'disable')), ('0', 'none')),
            (dict(on, handoff=None), ('0', 'outdated')),
            (dict(on, handoff=None, zygisk=0), ('0', 'outdated')),
        )
        for options, expected in cases:
            result, fields, _, _ = self.bridge(**options)
            self.assertEqual((result, self.handoff), ('ok', expected), options)
        # An outdated companion still shows its own status and mono setting.
        _, fields, _, _ = self.bridge(**on, mono=1, handoff=None)
        self.assertEqual(fields[2:], ('1', 'enabled'))
        # The switch edits only its own line in the companion's config.
        main = (ROOT/'config.sh').read_text().replace('ENABLE_NATIVE_RATE_PCM=0', 'ENABLE_NATIVE_RATE_PCM=1')
        companion = (MODULES/'native-pcm/config.sh').read_text()
        for mono in (0, 1):
            saved = companion.replace('MONO_MOVIE_CENTER=0', f'MONO_MOVIE_CENTER={mono}')
            enabled = saved.replace('HIRES_HANDOFF=0', 'HIRES_HANDOFF=1')
            result, fields, config, native = self.bridge('handoff1', **on, mono=mono)
            self.assertEqual((result, self.handoff, fields[2], config, native),
                             ('ok', ('1', 'enabled'), str(mono), main, enabled))
            result, fields, config, native = self.bridge('handoff0', **on, mono=mono, handoff=1)
            self.assertEqual((result, self.handoff, fields[2], config, native),
                             ('ok', ('0', 'enabled'), str(mono), main, saved))
        # The mono switch leaves it alone.
        _, _, _, native = self.bridge('mono1', **on, handoff=1)
        self.assertEqual(native, enabled)
        # Nothing to change without the companion, or in one from before the setting.
        result, _, _, _ = self.bridge('handoff1', setting=1)
        self.assertEqual((result, self.handoff), ('failed', ('0', 'none')))
        result, _, _, native = self.bridge('handoff1', **on, handoff=None)
        self.assertEqual((result, self.handoff, native),
                         ('failed', ('0', 'outdated'), companion.replace('HIRES_HANDOFF=0\n', '')))

    def test_gazelle_fresh_install(self):
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stderr)
        for path in ('app/FireTVAV/FireTVAV.apk', 'vendor/lib/libfiretvav_iecpos.so'):
            self.assertEqual((self.module/'system'/path).read_bytes(),
                             (self.module/'bin'/Path(path).name).read_bytes())
        # Magisk skips a module with a zygisk folder while Zygisk is off.
        self.assertFalse((self.module/'zygisk').exists())
        self.assertTrue(os.access(self.module/'scripts/settings-event.sh', os.X_OK))
        self.assertFalse((self.module/'system/bin/aparam').exists())
        self.assertEqual(self.utility.read_bytes(), STOCK)

    def test_karat_fresh_and_already_corrected_overlay(self):
        for _ in range(2):
            result = self.install(TEST_DEVICE='karat')
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertFalse((self.module/'system/app').exists())
            self.assertFalse((self.module/'system/vendor').exists())
            self.assertFalse((self.module/'zygisk').exists())
            overlay = self.module/'system/bin/aparam'
            self.assertEqual(hashlib.sha256(overlay.read_bytes()).hexdigest(), FIXED)
            self.assertEqual(overlay.stat().st_mode & 0o777, 0o755)
            # A previous module can expose its corrected overlay at install time.
            self.utility.write_bytes(overlay.read_bytes())

    def test_migration_including_pending_updates(self):
        old = [self.legacy(parent, ident) for parent in ('modules', 'modules_update') for ident in IDS]
        unrelated = self.legacy(ident='unrelated_module')
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(all((p/'disable').exists() for p in old))
        self.assertFalse((unrelated/'disable').exists())
        self.assertTrue(all((p/'module.prop').exists() for p in old))
        self.assertEqual(self.install().returncode, 0)  # Repeat install is safe.

    def test_each_legacy_module_alone(self):
        for ident in IDS:
            p = self.legacy(ident=ident)
            self.assertEqual(self.install().returncode, 0)
            self.assertTrue((p/'disable').exists())

    def test_rejected_install_keeps_existing_modules_enabled(self):
        old = [self.legacy(ident=ident) for ident in IDS]
        for env in ({'TEST_VERIFY': 'no'}, {'BOOTMODE': 'false'}, {'TEST_DEVICE': 'raven'}, {'TEST_PERMISSIONS': 'no'}):
            self.assertNotEqual(self.install(**env).returncode, 0)
            self.assertTrue(all(not (p/'disable').exists() for p in old))
        self.utility.write_bytes(b'unknown utility')
        self.assertNotEqual(self.install(TEST_DEVICE='karat').returncode, 0)
        self.assertTrue(all(not (p/'disable').exists() for p in old))
        (self.module/'bin/frida-inject').write_text('corrupt')
        self.assertNotEqual(self.install().returncode, 0)
        self.assertTrue(all(not (p/'disable').exists() for p in old))

    def test_migration_rollback_preserves_prior_state(self):
        existing = self.legacy(ident=IDS[0], marker='disable')
        first = self.legacy(ident=IDS[1])
        failing = self.legacy(parent='modules_update', ident=IDS[0])
        result = self.run_shell('''
. "$MODPATH/scripts/legacy.sh"
touch() { [ "$1" != "$FAIL_MARKER" ] || return 1; command touch "$@"; }
disable_legacy_modules "$ADB_ROOT"
''', ADB_ROOT=str(self.adb), FAIL_MARKER=str(failing/'disable'))
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue((existing/'disable').exists())
        self.assertFalse((first/'disable').exists())
        self.assertFalse((failing/'disable').exists())

    def test_removed_legacy_not_reenabled(self):
        old = self.legacy(marker='remove')
        self.assertEqual(self.install().returncode, 0)
        self.assertTrue((old/'remove').exists())
        self.assertFalse((old/'disable').exists())

    def test_supervisor_starts_both_workers_and_isolates_traps(self):
        result = self.service()
        self.assertEqual(result.returncode, 0, result.stderr)
        for name in ('dolby.start', 'dolby.exit', 'dts.start', 'dts.exit'):
            self.assertTrue((self.module/name).exists(), name)

    def test_karat_never_starts_video_worker(self):
        (self.module/'video').mkdir()
        (self.module/'video/service.sh').write_text('touch "$1/video-started"\n')
        (self.module/'customize.sh').write_bytes(self.installer_template)
        write_manifest(self.module)
        self.assertEqual(self.install(TEST_DEVICE='karat').returncode, 0)
        shutil.copyfile(self.module/'system/bin/aparam', self.utility)
        result = self.service(TEST_DEVICE='karat')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse((self.module/'video-started').exists())

    def test_supervisor_rejects_active_legacy(self):
        self.legacy(parent='modules_update', ident=IDS[1])
        self.assertNotEqual(self.service().returncode, 0)
        self.assertIn('LEGACY_MODULE_ENABLED', (self.module/'status.txt').read_text())
        self.assertFalse((self.module/'dts.start').exists())
        self.assertFalse((self.module/'dolby.start').exists())

    def test_supervisor_accepts_disabled_legacy_after_install(self):
        self.legacy()
        self.assertEqual(self.install().returncode, 0)
        self.assertEqual(self.service().returncode, 0)
        self.assertTrue((self.module/'dts.start').exists())

    def test_supervisor_checks_overlay_before_starting(self):
        self.assertNotEqual(self.service(TEST_DEVICE='karat').returncode, 0)
        self.assertIn('KARAT_OVERLAY_UNAVAILABLE', (self.module/'status.txt').read_text())
        self.assertFalse((self.module/'dolby.start').exists())
        self.assertEqual(self.install(TEST_DEVICE='karat').returncode, 0)
        shutil.copyfile(self.module/'system/bin/aparam', self.utility)
        self.assertEqual(self.service(TEST_DEVICE='karat').returncode, 0)

    def test_vc1_setting(self):
        # Off and hidden, on, and off again. Only a new choice clears an earlier failure.
        for command, vc1, setting, failed in (('status', '0', '0', True), ('wvc1', '0', '1', False),
                                              ('wvc0', '1', '0', False), ('ac40', '0', '0', True)):
            result, _, config, _ = self.bridge(command, vc1=vc1)
            self.assertEqual((result, self.vc1, self.vc1_failed), ('ok', (setting, vc1), failed), command)
            self.assertIn(f'\nENABLE_VC1_DECODER={setting}\n', config)
        self.bridge('status', vc1='failed', lines=['ENABLE_VC1_DECODER=1'])
        self.assertEqual((self.vc1, self.vc1_failed), (('1', 'failed'), True))
        self.bridge('status', device='karat', vc1='1')
        self.assertEqual(self.vc1, ('0', 'unavailable'))

    def test_hdmi_input_setting(self):
        # Off, on, and off again. Only a new choice clears an earlier failure.
        for command, state, setting, failed in (('status', '0', '0', True), ('hdmiin1', '0', '1', False),
                                                ('hdmiin0', '1', '0', False), ('ac40', '0', '0', True)):
            result, _, config, _ = self.bridge(command, hdmi_input=state)
            self.assertEqual((result, self.hdmi_input, self.hdmi_input_failed), ('ok', (setting, state), failed), command)
            self.assertIn(f'\nENABLE_HDMI_INPUT_48K={setting}\n', config)
        self.bridge('status', hdmi_input='failed', lines=['ENABLE_HDMI_INPUT_48K=1'])
        self.assertEqual((self.hdmi_input, self.hdmi_input_failed), (('1', 'failed'), True))
        self.bridge('status', device='karat', hdmi_input='1')
        self.assertEqual(self.hdmi_input, ('0', 'unavailable'))

    def test_hdmi_input_starts_early_when_on(self):
        # Before the MVC part, which ends the script when it is off. A failure does not stop the rest.
        (self.module/'post-fs-data.sh').write_bytes((ROOT/'post-fs-data.sh').read_bytes())
        ran = self.base/'input-start'
        (self.module/'scripts/hdmi-input-rate.sh').write_text(f'echo "$1 $2" >> "{ran}"\nexit 1\n')
        (self.module/'scripts/usb-direct.sh').write_text('usb_direct_start() { echo next; }\nusb_direct_companion() { :; }\n')
        for device, setting, started in (('gazelle', 1, True), ('gazelle', 0, False), ('karat', 1, False)):
            ran.unlink(missing_ok=True)
            (self.module/'config.sh').write_text(f'ENABLE_MVC3D=0\nENABLE_HDMI_INPUT_48K={setting}\n')
            result = self.run_shell('. "$MODPATH/post-fs-data.sh"', TEST_DEVICE=device)
            self.assertEqual((result.returncode, result.stdout), (0, 'next\n'), result.stderr)
            self.assertEqual(ran.read_text() if ran.exists() else '', f'{self.module} start\n' if started else '')

    def test_vc1_start_mark(self):
        # The mark goes once Android is up, and stays when the module is off.
        (self.module/'vc1').mkdir()
        mark = self.module/'vc1/starting'
        mark.touch()
        (self.module/'disable').touch()
        self.assertEqual(self.service().returncode, 0)
        self.assertTrue(mark.exists())
        (self.module/'disable').unlink()
        self.service()
        for _ in range(100):
            if not mark.exists():
                break
            time.sleep(0.05)
        self.assertFalse(mark.exists())

    def test_supervisor_disabled_or_corrupt(self):
        (self.module/'disable').touch()
        self.assertEqual(self.service().returncode, 0)
        self.assertFalse((self.module/'dts.start').exists())
        (self.module/'disable').unlink()
        (self.module/'scripts/dts-service.sh').write_text('corruption')
        self.assertNotEqual(self.service().returncode, 0)
        self.assertIn('CORRUPT_PAYLOAD', (self.module/'status.txt').read_text())
        self.assertFalse((self.module/'dolby.start').exists())


unittest.main(argv=[__file__], verbosity=2)
