#!/usr/bin/env python3
"""Direct USB output's boot part and Android's volume for a USB DAC (scripts/usb-direct.sh) in an isolated harness."""
import hashlib
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]/'modules/main'
# The parts of Android's USB audio list that the script changes, or must not.
POLICY = '''<?xml version="1.0" encoding="UTF-8"?>
<module name="usb" halVersion="2.0">
    <mixPorts>
        <mixPort name="usb_accessory output" role="source"/>
        <mixPort name="usb_device output" role="source"/>
        <mixPort name="usb_device input" role="sink"/>
    </mixPorts>
    <routes>
        <route type="mix" sink="USB Host Out"
               sources="usb_accessory output"/>
        <route type="mix" sink="USB Device Out"
               sources="usb_device output"/>
        <route type="mix" sink="USB Headset Out"
               sources="usb_device output"/>
        <route type="mix" sink="usb_device input"
               sources="USB Device In,USB Headset In"/>
    </routes>
</module>
'''
# Fire OS's commands, as far as the script uses them, on files in one folder: device, muted, <device> and more.
STUBS = {
    'getprop': '''case "$1" in
    ro.product.device) echo "${TEST_PRODUCT:-gazelle}" ;;
    ro.build.display.id) echo "${TEST_BUILD-PS7718.5826N}" ;;
    sys.boot_completed) [ ! -e "$TEST/booting" ] && echo 1 ;;
    highresaudio.enable) cat "$TEST/hires" 2>/dev/null ;;
esac''',
    'resetprop': '[ ! -e "$TEST/noprop" ] && echo "$*" >> "$TEST/resetprop"',
    # Android's saved volumes are files too, with null for none. stuck: changes are ignored without an error, one: only
    # that name=value is. half: the second volume fails. sticky: a volume that is low stays so.
    'settings': '''case "$1 $2" in
    "get secure") cat "$TEST/told" ;;
    "get system") [ -e "$TEST/unreadable" ] || cat "$TEST/$3" ;;
    "put system") [ ! -e "$TEST/half" ] || [ "$3$4" != volume_music_usb_device4 ] || exit 1
        echo "$3=$4" >> "$TEST/settings"
        [ -e "$TEST/stuck" ] || [ "$3=$4" = "$(cat "$TEST/one" 2>/dev/null)" ] ||
            { [ -e "$TEST/sticky" ] && [ "$(cat "$TEST/$3")" = 4 ]; } || echo "$4" > "$TEST/$3" ;;
    "delete system") echo "$3" >> "$TEST/settings"; [ -e "$TEST/stuck" ] || echo null > "$TEST/$3" ;;
esac''',
    'log': 'echo "$*" >> "$TEST/log"',
    # Fire OS's equipment control, told whether a hearing aid is connected.
    'am': '''[ "$*" = "broadcast -p com.amazon.tv.devicecontrol -a\
 android.bluetooth.hearingaid.profile.action.CONNECTION_STATE_CHANGED --ei android.bluetooth.profile.extra.STATE $8" ] ||
    echo "$*" >> "$TEST/told-wrong"
echo "$8" >> "$TEST/tells"
[ ! -e "$TEST/deaf" ] || exit 1
# A real hearing aid stays: Fire OS asks Bluetooth when it is told that one is gone.
if [ "$8" = 2 ] || [ -e "$TEST/real" ]; then echo 1; else echo 0; fi > "$TEST/told"''',
    'chcon': '[ ! -e "$TEST/fails" ] && echo "$1" >> "$TEST/chcon"',
    'mount': '[ "$1 $2" = "-o bind" ] && cp "$4" "$TEST/under" && cp "$3" "$4" && echo "$4" >> "$TEST/mounts"',
    'umount': 'cp "$TEST/under" "$1" && echo "-$1" >> "$TEST/mounts"',
    # silent: no answer at all. misses: that many times the levels of USB DACs are missing.
    'dumpsys': '''echo x >> "$TEST/reads"
[ ! -e "$TEST/silent" ] || exit 1
misses=$(cat "$TEST/misses" 2>/dev/null)
[ "${misses:-0}" = 0 ] || echo "$((misses - 1))" > "$TEST/misses"
level() { [ "${misses:-0}" != 0 ] || cat "$TEST/$1"; }
cat <<EOF
Stream volumes (device: index)
- STREAM_RING:
   Muted: false
   Max: 30
   Current: 4000 (usb_device): 9, 4000000 (usb_headset): 9, 40000000 (default): 15
   Devices: usb_headset
- STREAM_MUSIC:
   Muted: $(cat "$TEST/muted")
   Min: 0
   Max: 30
   Current: 400 (hdmi): 30, 4000 (usb_device): $(level usb_device), 4000000 (usb_headset): $(level usb_headset), 40000000 (default): 15
   Devices: $(cat "$TEST/device")
- STREAM_ALARM:
   Muted: false
   Max: 30
   Devices: speaker
EOF''',
    'media': '''[ "$*" = "volume --stream 3 --set $5" ] || exit 1
[ ! -e "$TEST/fails" ] || exit 1
echo "$5" >> "$TEST/attempts"
[ ! -e "$TEST/ignored" ] || exit 0
[ ! -e "$TEST/lost" ] || { echo > "$TEST/$(cat "$TEST/device")"; exit 0; }
echo "$5" > "$TEST/$(cat "$TEST/device")"
echo "$5" > "$TEST/volume_music_$(cat "$TEST/device")"
echo "$5" >> "$TEST/sets"
[ ! -e "$TEST/gone" ] || echo hdmi > "$TEST/device"''',
    'logcat': 'echo "$*" >> "$TEST/logcat"; exec cat "$TEST/changes"',
    'busybox': '[ "$*" = "inotifyd - $TEST/dev/snd:nd $TEST/module:nd $TEST/runtime:n" ] || exit 1; exec cat "$TEST/plugged"',
    'sleep': 'echo "$1" >> "$TEST/sleeps"; exec /bin/sleep 0.02',
}
ACTIVE = '<mixPort name="usb_device direct"/>'


class UsbDirect(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='usb-direct-', ignore_cleanup_errors=True)
        self.addCleanup(self.temp.cleanup)  # after the watcher
        self.base = Path(self.temp.name)
        self.module, self.bin = self.base/'module', self.base/'bin'
        self.policy = self.base/'vendor/etc/usb_audio_policy_configuration.xml'
        self.runtime = self.base/'runtime'
        for folder in (self.module, self.bin, self.policy.parent, self.runtime, self.base/'dev', self.base/'proc/asound',
                       self.base/'vendor/lib/hw'):
            folder.mkdir(parents=True)
        for name, text in STUBS.items():
            (self.bin/name).write_text('#!/bin/sh\n' + text + '\n')
            (self.bin/name).chmod(0o755)
        script = (ROOT/'scripts/usb-direct.sh').read_text()
        self.policy.write_text(POLICY)
        files = re.findall(r'^([0-9a-f]{64})  (\S+)$', script, re.M)
        self.assertEqual([name for _, name in files],
                         ['$1', '/vendor/lib/hw/audio.usb.default.so', '/vendor/lib/libalsautils.so'])
        for digest, name in files:
            path = self.policy if name == '$1' else self.base/name[1:]
            if name != '$1':
                path.write_text(name)
            script = script.replace(digest, hashlib.sha256(path.read_bytes()).hexdigest())
        script = script.replace('/data/adb/magisk/busybox', str(self.bin/'busybox'))
        for name, path in (('USB_RUNTIME=/dev/firetv_dtshd', self.runtime),
                           ('USB_COMPANION=/data/adb/modules/firetv_native_pcm', self.base/'companion')):
            self.assertEqual(script.count(name + '\n'), 1)
            script = script.replace(name + '\n', f'{name.split("=")[0]}={path}\n')
        script = re.sub(r'(?<![\w.$])/(vendor|dev(?!/null)|proc)/', lambda m: f'{self.base}/{m[1]}/', script)
        (self.base/'usb-direct.sh').write_text(script)
        self.config()
        self.state(device='usb_headset', muted='false', usb_headset=15, usb_device=15, told='null',
                   volume_music_usb_headset=15, volume_music_usb_device='null')
        (self.base/'proc/asound/cards').write_text(' 1 [Pro            ]: USB-Audio - DAC\n')
        self.env = {**os.environ, 'PATH': f'{self.bin}:{os.environ["PATH"]}', 'TEST': str(self.base)}

    def tearDown(self):
        self.assertEqual(self.read('told-wrong'), [])
        self.assertEqual([line for line in self.read('settings') if line.endswith('=null')], [], 'none is no value to save')

    def config(self, pcm=1, usb=1, control=1):
        lines = [f'ENABLE_NATIVE_RATE_PCM={pcm}', f'ENABLE_USB_DIRECT={usb}', f'USB_VOLUME_CONTROL={control}']
        (self.module/'config.sh').write_text(''.join(line + '\n' for line in lines if not line.endswith('None')))

    def active(self, line=False):
        """As after a boot with direct USB output on, and the audio runtime ready."""
        self.config(control=0 if line else 1)
        self.ready()
        self.policy.write_text(ACTIVE + ('<!-- line output -->' if line else ''))

    def ready(self, guard=True, hires=1):
        for name, there in (('ready', True), ('usb-guard', guard)):
            (self.runtime/name).touch() if there else (self.runtime/name).unlink(missing_ok=True)
        self.state(hires=hires)

    def ours(self):
        return (self.module/'usb-remote').exists()

    def state(self, **values):
        for name, value in values.items():
            (self.base/name).write_text(f'{value}\n')

    def read(self, name):
        path = self.base/name
        return path.read_text().split('\n')[:-1] if path.exists() else []

    def command(self, text):
        return ['sh', '-c', f'. "{self.base}/usb-direct.sh"; {text}', 'sh', str(self.module), str(self.runtime)]

    def shell(self, text, code=0, **env):
        run = subprocess.run(self.command(text), env={**self.env, **env}, capture_output=True, text=True, timeout=10)
        self.assertEqual(run.returncode, code, run.stderr)
        self.assertEqual(run.stderr, '')
        return run.stdout.strip()

    def started(self):
        return (self.module/'usb-volume').exists()

    def saved(self):
        return self.read('volume_music_usb_headset') + self.read('volume_music_usb_device')

    def record(self):
        path = self.module/'usb-volume-before'
        return path.read_text().split() if path.exists() else None

    BEFORE = ['volume_music_usb_headset=15', 'volume_music_usb_device=null']

    # ---- at boot
    def test_adds_a_direct_output_for_both_kinds_of_usb_dac(self):
        for control, line in ((1, False), (None, False), (0, True)):
            self.policy.write_text(POLICY)
            self.config(control=control)
            self.shell('usb_direct_start "$1"')
            tree = ET.fromstring(self.policy.read_text())
            ports = [port.attrib for port in tree.iter('mixPort')]
            self.assertEqual(ports.pop(2), {'name': 'usb_device direct', 'role': 'source', 'flags': 'AUDIO_OUTPUT_FLAG_DIRECT'})
            # 32-bit for every DAC, the rates of the one that is there, and stereo only. No 16-bit or float, which Amazon
            # Music would play direct before the audio runtime is ready.
            self.assertEqual([profile.attrib for profile in tree.iter('profile')],
                             [{'name': '', 'format': 'AUDIO_FORMAT_PCM_' + bits, 'channelMasks': 'AUDIO_CHANNEL_OUT_STEREO'}
                              for bits in ('32_BIT', '24_BIT_PACKED', '8_24_BIT')])
            self.assertEqual(ports, [port.attrib for port in ET.fromstring(POLICY).iter('mixPort')])
            self.assertEqual({route.get('sink'): route.get('sources') for route in tree.iter('route')},
                             {'USB Host Out': 'usb_accessory output',
                              'USB Device Out': 'usb_device output,usb_device direct',
                              'USB Headset Out': 'usb_device output,usb_device direct',
                              'usb_device input': 'USB Device In,USB Headset In'})
            self.assertEqual('<!-- line output -->' in self.policy.read_text(), line)
            self.shell('usb_direct_active')
            self.shell('usb_line_output', code=0 if line else 1)
        self.assertEqual(self.read('resetprop'), ['-n audio.safemedia.bypass true'] * 3)
        self.assertEqual(self.read('chcon'), ['u:object_r:vendor_configs_file:s0'] * 3)
        self.assertEqual(list((self.base/'dev').iterdir()), [], 'no copies left')

    def unchanged(self):
        self.assertEqual(self.policy.read_text(), POLICY)
        self.assertEqual((self.read('mounts'), self.read('resetprop'), list((self.base/'dev').iterdir())), ([], [], []))

    def test_off_changes_nothing(self):
        for pcm, usb in ((0, 1), (1, 0), (1, None)):
            self.config(pcm=pcm, usb=usb)
            self.shell('usb_direct_start "$1"')
            self.unchanged()
        self.config()
        for name in ('disable', 'remove'):
            (self.module/name).touch()
            self.shell('usb_direct_start "$1"')
            self.unchanged()
            (self.module/name).unlink()

    def test_unknown_firmware_changes_nothing(self):
        self.shell('usb_direct_start "$1"', code=1, TEST_PRODUCT='karat')
        self.unchanged()
        for name in ('lib/hw/audio.usb.default.so', 'lib/libalsautils.so'):
            path = self.base/'vendor'/name
            before = path.read_bytes()
            path.write_bytes(before + b'x')
            self.shell('usb_direct_start "$1"', code=1)
            self.unchanged()
            self.assertEqual(self.shell('usb_direct_status "$1" "$2"'), 'unavailable,unavailable')
            path.write_bytes(before)
        self.policy.write_text(POLICY + '\n')
        self.shell('usb_direct_start "$1"', code=1)
        self.assertEqual((self.read('mounts'), self.read('resetprop')), ([], []))

    def test_untested_build_changes_nothing(self):
        # Also one that has the same files, and names which only contain the tested one.
        for build in ('PS7717.5741', 'PS7719.1', '', 'PS7718.5826', 'PS7718.5826N2', 'PS7718.5826N PS7719.1'):
            self.shell('usb_direct_start "$1"', code=1, TEST_BUILD=build)
            self.unchanged()
            self.assertEqual(self.shell('usb_direct_status "$1" "$2"', TEST_BUILD=build), 'unavailable,unavailable')
        self.shell('usb_direct_start "$1"')
        self.shell('usb_direct_active')

    def test_the_companion_follows_the_direct_output(self):
        companion, start = self.base/'companion', 'usb_direct_start "$1"; result=$?; usb_direct_companion; exit $result'
        marker = companion/'usb-direct'
        self.shell(start)  # not installed
        self.assertFalse(companion.exists())
        for active, options, env, code, expected in (
                (True, {}, {}, 0, True), (False, {}, {}, 0, False), (True, dict(usb=0), {}, 0, False), (True, dict(pcm=0), {}, 0, False),
                (True, {}, dict(TEST_BUILD='PS7717.5741'), 1, False), (True, {}, dict(TEST_PRODUCT='karat'), 1, False)):
            for before in (False, True):  # its own script may have run already, for better or worse
                self.policy.write_text(POLICY)
                companion.mkdir(exist_ok=True)
                for path, there in ((companion/'active', active), (marker, before)):
                    path.touch() if there else path.unlink(missing_ok=True)
                self.config(**options)
                self.shell(start, code=code, **env)
                self.assertEqual(marker.exists(), expected, (active, options, env, before))
        # The list could not be put in place on a tested build.
        self.policy.write_text(POLICY)
        self.config()
        marker.touch()
        self.state(fails=1)
        self.shell(start, code=1)
        self.assertFalse(marker.exists())

    def test_a_failure_leaves_the_volume_limit(self):
        self.state(fails=1)
        self.shell('usb_direct_start "$1"', code=1)
        self.unchanged()

    def test_a_limit_that_stays_leaves_no_direct_output(self):
        self.state(noprop=1)
        self.shell('usb_direct_start "$1"', code=1)
        self.assertEqual((self.policy.read_text(), self.read('mounts')), (POLICY, [str(self.policy), f'-{self.policy}']))
        self.assertEqual(list((self.base/'dev').iterdir()), [])

    # ---- for the app
    def test_status(self):
        status = 'usb_direct_status "$1" "$2"'
        for control in (1, 0):
            self.config(usb=0, control=control)
            self.assertEqual(self.shell(status), f'0,{control}')
        self.config(control=None)
        self.assertEqual(self.shell(status), '0,1')
        for line in (False, True):
            self.active(line)
            for name in ('ready', 'usb-guard'):
                (self.runtime/name).unlink(missing_ok=True)
            volume = 0 if line else 1
            self.assertEqual(self.shell(status), f'starting,{volume}')
            (self.runtime/'ready').touch()
            self.assertEqual(self.shell(status), f'noguard,{volume}')
            (self.runtime/'usb-guard').touch()
            # Without Fire OS's hi-res path there is no direct output: the runtime may have ended for good.
            self.state(hires='')
            self.assertEqual(self.shell(status), f'0,{volume}')
            self.state(hires=1)
            self.assertEqual(self.shell(status), f'1,{volume}')
        self.policy.write_text(POLICY)
        self.assertEqual(self.shell(status, TEST_PRODUCT='karat'), 'unavailable,unavailable')

    # ---- Android's saved volumes
    def test_switching_on_saves_a_low_volume_for_the_next_boot(self):
        for control in (1, 0, None):
            (self.module/'usb-volume').touch()
            (self.base/'settings').unlink(missing_ok=True)
            self.config(control=control)
            self.shell('usb_volume_switched "$1"')
            self.assertEqual(self.read('settings'), ['volume_music_usb_headset=4', 'volume_music_usb_device=4'])
            self.assertFalse(self.started())
            # What they were before the first change is kept, however often it is switched.
            self.assertEqual(self.record(), self.BEFORE)

    def test_switching_off_puts_the_volumes_back(self):
        for options in (dict(pcm=0), dict(usb=0), dict(usb=0, control=0), 'disable', 'remove'):
            for device, sets in (('hdmi', []), ('usb_headset', ['15']), ('usb_device', ['4'])):
                self.state(device=device, told=1)
                (self.module/'usb-remote').touch()
                self.config()
                self.shell('usb_volume_switched "$1"; usb_volume_check "$1"', code=1 if device == 'hdmi' else 0)
                (self.base/'sets').unlink(missing_ok=True)
                self.state(**{device: 30})
                if isinstance(options, dict):
                    self.config(**options)
                else:
                    (self.module/options).touch()
                self.shell('usb_volume_switched "$1"')
                self.assertEqual(self.saved(), ['15', 'null'], (options, device))
                # Android itself saves the volume that is in use, so that is set first.
                self.assertEqual((self.read('sets'), self.read('told'), self.started()), (sets, ['0'], False))
                self.assertIsNone(self.record())
                # Nothing here changes the volume any more.
                self.shell('usb_volume_check "$1"', code=1)
                self.assertEqual(self.saved(), ['15', 'null'])
                for name in ('disable', 'remove'):
                    (self.module/name).unlink(missing_ok=True)

    def test_never_switched_on_nothing_to_put_back(self):
        self.config(usb=0)
        self.shell('usb_volume_switched "$1"; usb_volume_run "$1"')
        self.assertEqual((self.read('settings'), self.read('sets'), self.read('tells'), self.read('log')), ([], [], [], []))

    def test_volumes_that_cannot_be_read_are_not_changed(self):
        self.state(unreadable=1)
        self.shell('usb_volume_switched "$1"', code=1)
        self.assertEqual((self.read('settings'), self.record()), ([], None))

    def test_switching_on_without_a_record_is_taken_back(self):
        self.state(unreadable=1, usb_headset=11)
        for key, value, before in (('ENABLE_USB_DIRECT', 1, dict(usb=0, control=0)), ('ENABLE_NATIVE_RATE_PCM', 1, dict(pcm=0, control=0)),
                                   ('USB_VOLUME_CONTROL', 0, dict()), ('USB_VOLUME_CONTROL', 1, dict(control=0)),
                                   ('ENABLE_USB_DIRECT', 1, dict())):
            self.config(**before)
            config = (self.module/'config.sh').read_text()
            self.shell(f'usb_direct_set "$1" {key} {value}', code=1)
            self.assertEqual((self.module/'config.sh').read_text(), config, (key, value))
            self.assertEqual((self.read('settings'), self.read('sets'), self.record()), ([], [], None))
        # Switched on by hand all the same, or by an earlier version: nothing moves the volume or the remote.
        for line in (True, False):
            self.active(line)
            self.shell('usb_volume_check "$1"', code=1)
            self.shell('usb_volume_settle "$1"')
        self.assertEqual((self.read('settings'), self.read('sets'), self.read('tells'), self.started()), ([], [], [], False))
        # Once they can be read, it goes on, and the way back is there.
        (self.base/'unreadable').unlink()
        self.active(line=True)
        self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('sets'), self.record()), (['30'], self.BEFORE))
        self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 0')
        self.assertEqual(self.saved(), ['15', 'null'])

    def test_switching_on_that_fails_later_puts_the_volumes_back(self):
        # The first volume can be saved, the second can't.
        self.state(half=1, device='hdmi')
        self.config(usb=0)
        self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 1', code=1)
        self.assertEqual((self.saved(), self.shell('usb_setting "$1" ENABLE_USB_DIRECT')), (['15', 'null'], '0'))

    # From, to, the volumes just before. The record from before the first change is another one, 15 and null.
    SWITCHES = ((1, 0, ['11', '17']), (0, 1, ['30', '30']))

    def switched(self, control, volumes):
        """As in use with direct USB output on: recorded, started low if it has volume control, and changed since."""
        (self.module/'usb-volume-before').write_text(''.join(line + '\n' for line in self.BEFORE))
        self.active(line=not control)
        (self.module/'usb-volume').touch() if control else (self.module/'usb-volume').unlink(missing_ok=True)
        self.state(device='hdmi', volume_music_usb_headset=volumes[0], volume_music_usb_device=volumes[1])

    def test_a_failed_switch_leaves_the_volumes_just_before_it(self):
        ways = (dict(half=1), dict(stuck=1), dict(one='volume_music_usb_headset=4'), dict(one='volume_music_usb_device=4'))
        for before, after, volumes in self.SWITCHES:
            for way in ways:
                self.switched(before, volumes)
                self.state(**way)
                config = (self.module/'config.sh').read_text()
                self.shell(f'usb_direct_set "$1" USB_VOLUME_CONTROL {after}', code=1)
                self.assertEqual((self.saved(), self.started()), (volumes, bool(before)), (before, way))
                self.assertEqual((self.module/'config.sh').read_text(), config)
                self.assertEqual((self.record(), self.read('sets')), (self.BEFORE, []))
                for name in way:
                    (self.base/name).unlink()
            # Nothing in the way: both are low, and it starts anew.
            self.shell(f'usb_direct_set "$1" USB_VOLUME_CONTROL {after}')
            self.assertEqual((self.saved(), self.started(), self.record()), (['4', '4'], False, self.BEFORE))
        self.assertEqual(self.read('log'), [])

    def test_a_failed_start_keeps_a_volume_from_after_the_record(self):
        # Switched off, turned down since, and on again before a reboot: not back to a louder one from before, also if
        # there is still a record of that.
        self.config(usb=0)
        (self.module/'usb-volume-before').write_text(''.join(line + '\n' for line in self.BEFORE))
        for way in ('half', 'stuck'):
            self.state(volume_music_usb_headset=9, volume_music_usb_device=7, **{way: 1})
            self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 1', code=1)
            self.assertEqual((self.saved(), self.shell('usb_setting "$1" ENABLE_USB_DIRECT')), (['9', '7'], '0'))
            self.assertEqual(self.record(), self.BEFORE)
            (self.base/way).unlink()

    def test_switching_off_leaves_a_level_alone_that_cannot_be_read(self):
        before = ['volume_music_usb_headset=30', 'volume_music_usb_device=null']

        def off(code, **state):
            """In use at that level, 30 before: what is left of it, and of the record."""
            self.config()
            (self.module/'usb-volume-before').write_text('\n'.join(before) + '\n')
            (self.base/'sets').unlink(missing_ok=True)
            self.state(**{'device': 'usb_headset', 'volume_music_usb_headset': 4, **state})
            self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 0', code=code)
            self.assertEqual((self.shell('usb_setting "$1" ENABLE_USB_DIRECT'), self.saved()), ('0', ['30', 'null']))
            return self.read('usb_headset'), self.read('sets'), self.record()
        # Missing once: the next answer counts.
        self.assertEqual(off(0, usb_headset=3, misses=1), (['3'], [], None))
        # Missing for good, or no answer: not touched, reported, and the record is there to try again.
        self.assertEqual(off(1, usb_headset=3, misses=99), (['3'], [], before))
        self.state(misses=0)
        self.assertEqual(off(1, usb_headset=3, silent=1), (['3'], [], before))
        (self.base/'silent').unlink()
        # Android names no output while the Cube sleeps: then no DAC is in use.
        self.assertEqual(off(0, usb_headset=3, device=''), (['3'], [], None))

    def test_switching_off_turns_a_line_output_down_after_a_missing_level(self):
        for misses in (0, 1, 2):
            self.active(line=True)
            (self.module/'usb-volume-before').write_text(''.join(line + '\n' for line in self.BEFORE))
            (self.base/'sets').unlink(missing_ok=True)
            self.state(usb_headset=30, volume_music_usb_headset=30, misses=misses)
            self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 0')
            self.assertEqual((self.read('usb_headset'), self.read('sets'), self.saved(), self.record()),
                             (['15'], ['15'], ['15', 'null'], None))
            # Android saves the volume in use a moment after it is set: only then the saved ones are written.
            self.assertEqual(self.read('sleeps'), ['1'] * (misses + 1))
            (self.base/'sleeps').unlink()

    def test_final_volume_check_never_writes_again(self):
        self.active(line=True)
        (self.module/'usb-volume-before').write_text(''.join(line + '\n' for line in self.BEFORE))
        self.state(usb_headset=30, ignored=1)
        self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 0', code=1)
        self.assertEqual(self.read('attempts'), ['15'] * 3)
        self.assertEqual(len(self.read('reads')), 4)
        self.assertEqual(self.read('usb_headset'), ['30'])
        self.assertEqual(self.record(), self.BEFORE)

    def rebooted(self):
        """The next boot, with direct USB output off. $TEST/sets: only from then on."""
        self.policy.write_text(POLICY)
        (self.base/'sets').unlink(missing_ok=True)
        self.shell('usb_volume_run "$1"')

    def test_a_failed_first_start_leaves_nothing_for_the_next_boot(self):
        for way in ('half', 'stuck'):
            for device in ('hdmi', 'usb_headset'):
                self.config(usb=0)
                self.state(device=device, usb_headset=30, volume_music_usb_headset=30, volume_music_usb_device=17, **{way: 1})
                self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 1', code=1)
                self.assertEqual((self.saved(), self.record()), (['30', '17'], None), (way, device))
                (self.base/way).unlink()
                # The user turns it down, and that stays, as if direct output had never been tried.
                self.state(usb_headset=3, volume_music_usb_headset=3, volume_music_usb_device=6)
                self.rebooted()
                self.assertEqual((self.saved(), self.read('usb_headset'), self.read('sets')), (['3', '6'], ['3'], []))

    def test_a_failed_start_keeps_the_record_if_it_is_still_needed(self):
        # The first volume stays low: it has to be put back at the next boot.
        self.config(usb=0)
        self.state(device='hdmi', half=1, sticky=1, volume_music_usb_headset=11, volume_music_usb_device=17)
        self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 1', code=1)
        before = ['volume_music_usb_headset=11', 'volume_music_usb_device=17']
        self.assertEqual((self.saved(), self.record()), (['4', '17'], before))
        # One from before stays too, also after another try that leaves the volumes as they are.
        (self.base/'sticky').unlink()
        self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 1', code=1)
        self.assertEqual((self.saved(), self.record()), (['4', '17'], before))
        (self.base/'half').unlink()
        self.rebooted()
        self.assertEqual((self.saved(), self.record()), (['11', '17'], None))

    def test_a_volume_changed_after_switching_off_stays(self):
        for line in (False, True):
            for device in ('hdmi', 'usb_headset'):
                self.config(usb=0)
                self.state(device=device, usb_headset=30, volume_music_usb_headset=30, volume_music_usb_device=17)
                self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 1')
                self.active(line)
                self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 0')
                self.assertEqual((self.saved(), self.record()), (['30', '17'], None), (line, device))
                self.state(usb_headset=3, volume_music_usb_headset=3, volume_music_usb_device=6)
                # On again before a reboot: it is these that are recorded.
                self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 1')
                self.assertEqual(self.record(), ['volume_music_usb_headset=3', 'volume_music_usb_device=6'])
                self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 0')
                self.rebooted()
                self.assertEqual((self.saved(), self.read('usb_headset'), self.read('sets')), (['3', '6'], ['3'], []))

    def test_switching_off_only_turns_a_dac_in_use_down(self):
        for now, level, sets in ((30, '15', ['15']), (4, '4', []), (15, '15', [])):
            self.config()
            self.shell('usb_volume_switched "$1"')
            (self.base/'sets').unlink(missing_ok=True)
            self.state(usb_headset=now)
            self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 0')
            self.assertEqual((self.read('usb_headset'), self.read('sets'), self.saved()), ([level], sets, ['15', 'null']))
        # Unplugged in that moment: the saved volumes are what counts.
        self.config()
        self.shell('usb_volume_switched "$1"')
        self.state(usb_headset=30, gone=1)
        self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 0')
        self.assertEqual((self.saved(), self.record()), (['15', 'null'], None))
        (self.base/'gone').unlink()
        self.state(device='usb_headset')
        # It stays too loud, or doesn't say: the record is there to put it back at the next boot.
        for way in ('ignored', 'fails', 'lost'):
            self.config()
            self.shell('usb_volume_switched "$1"')
            self.state(usb_headset=30, **{way: 1})
            self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 0', code=1)
            self.assertEqual((self.shell('usb_setting "$1" ENABLE_USB_DIRECT'), self.record()), ('0', self.BEFORE))
            (self.base/way).unlink()

    def test_ignored_changes_do_not_switch_it_on(self):
        self.state(stuck=1, device='hdmi', volume_music_usb_headset=30, volume_music_usb_device=30)
        for key, off in (('ENABLE_USB_DIRECT', dict(usb=0)), ('ENABLE_NATIVE_RATE_PCM', dict(pcm=0))):
            self.config(**off)
            self.shell(f'usb_direct_set "$1" {key} 1', code=1)
            self.assertEqual((self.shell(f'usb_setting "$1" {key}'), self.saved()), ('0', ['30', '30']))

    def test_a_volume_that_cannot_be_put_back_is_logged(self):
        self.switched(1, ['11', '17'])
        self.state(half=1, sticky=1)
        self.shell('usb_direct_set "$1" USB_VOLUME_CONTROL 0', code=1)
        self.assertEqual((self.saved(), self.shell('usb_setting "$1" USB_VOLUME_CONTROL')), (['4', '17'], '1'))
        self.assertEqual(self.read('log'), ['-t FireTVAV Could not put back the volume of a USB DAC after a failed change'])

    def test_switching_off_stays_off_if_the_volumes_cannot_be_put_back(self):
        self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 1')
        self.state(stuck=1, device='hdmi')
        self.shell('usb_direct_set "$1" ENABLE_USB_DIRECT 0', code=1)
        self.assertEqual((self.shell('usb_setting "$1" ENABLE_USB_DIRECT'), self.record()), ('0', self.BEFORE))

    def test_an_untested_build_keeps_its_volumes(self):
        for word in ('usb_volume_switched "$1"', 'usb_direct_set "$1" ENABLE_NATIVE_RATE_PCM 1', 'usb_volume_run "$1"'):
            self.shell(word, TEST_BUILD='PS7717.5741')
        self.assertEqual((self.read('settings'), self.read('sets'), self.read('tells'), self.record()), ([], [], [], None))

    def test_the_record_stays_until_the_volumes_are_back(self):
        self.shell('usb_volume_switched "$1"')
        self.config(usb=0)
        self.state(stuck=1, device='hdmi')
        self.shell('usb_volume_switched "$1"', code=1)
        for command in ('usb_volume_restore', 'usb_volume_run'):  # and at the next boot
            self.assertEqual((self.saved(), self.record()), (['4', '4'], self.BEFORE))
            self.shell(f'{command} "$1"', code=1)
        self.assertEqual(self.read('log'), ['-t FireTVAV Could not put back the volume of a USB DAC; kept its record to try again'] * 3)
        (self.base/'stuck').unlink()
        self.shell('usb_volume_run "$1"')
        self.assertEqual((self.saved(), self.record(), len(self.read('log'))), (['15', 'null'], None, 3))

    def test_a_boot_without_direct_output_puts_the_volumes_back(self):
        """Switched off in config.sh by hand, or the first boot of a Fire OS that it isn't made for."""
        self.shell('usb_volume_switched "$1"')
        self.state(device='hdmi', booting=1)
        process = subprocess.Popen(self.command('usb_volume_run "$1"'), env=self.env)
        self.addCleanup(process.wait)
        self.until(lambda: len(self.read('sleeps')) > 2, 'waits for the boot')
        self.assertEqual(self.saved(), ['4', '4'])
        (self.base/'booting').unlink()
        self.assertEqual(process.wait(5), 0)
        self.assertEqual((self.saved(), self.record()), (['15', 'null'], None))

    def test_from_a_computer(self):
        folder = self.module/'scripts'
        folder.mkdir()
        (folder/'usb-direct.sh').write_text((self.base/'usb-direct.sh').read_text())

        def run(word, code=0):
            done = subprocess.run(['sh', str(folder/'usb-direct.sh'), word], env=self.env, capture_output=True, text=True, timeout=10)
            self.assertEqual((done.returncode, done.stderr), (code, ''))
            return done.stdout.strip(), (self.module/'config.sh').read_text().split()
        self.config(usb=0)
        for word, usb, control, saved in (('on', 1, 1, ['4', '4']), ('line', 1, 0, ['4', '4']), ('volume', 1, 1, ['4', '4']),
                                          ('off', 0, 1, ['15', 'null'])):
            self.assertEqual(run(word), ('Reboot to apply.', ['ENABLE_NATIVE_RATE_PCM=1', f'ENABLE_USB_DIRECT={usb}',
                                                              f'USB_VOLUME_CONTROL={control}']))
            self.assertEqual(self.saved(), saved, word)
        self.assertEqual(run('x', 2)[0], 'usb-direct.sh on|off|line|volume')
        run('on')
        self.state(stuck=1, device='hdmi')
        self.assertEqual(run('off', 1)[0], 'Could not change it.')
        # Read by the other scripts, it does nothing by itself.
        self.assertEqual(self.shell(':'), '')

    # ---- the volume
    def test_starts_low_once(self):
        self.active()
        for device in ('usb_headset', 'usb_device'):
            self.state(device=device)
            self.shell('usb_volume_check "$1"')
            self.assertEqual(self.read(device), ['4'])
            self.assertTrue(self.started())
            # From then on it is the user's.
            self.state(**{device: 22})
            self.shell('usb_volume_check "$1"')
            self.assertEqual(self.read(device), ['22'])
            (self.module/'usb-volume').unlink()
        self.assertEqual(self.read('sets'), ['4', '4'])

    def test_a_volume_below_the_start_is_kept(self):
        self.active()
        self.state(usb_headset=2)
        self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('sets'), self.started()), ([], True))

    def test_line_output_is_held_at_the_top(self):
        self.active(line=True)
        for level in (15, 29, 0):
            self.state(usb_headset=level)
            self.shell('usb_volume_check "$1"')
            self.shell('usb_volume_check "$1"')
        self.assertEqual(self.read('sets'), ['30'] * 3)
        # Volume control switched on since the boot: the low volume for the next one stays.
        self.config(control=1)
        self.state(usb_headset=12)
        self.shell('usb_volume_check "$1"')
        self.assertEqual(self.read('sets'), ['30'] * 3)
        self.config(control=0)
        # Muted stays muted.
        self.state(usb_headset=12, muted='true')
        self.shell('usb_volume_check "$1"')
        self.assertEqual(self.read('usb_headset'), ['12'])

    def test_line_output_goes_to_the_top_only_once_direct_output_works(self):
        self.active(line=True)
        for guard, hires, ready in ((True, 1, False), (False, 1, True), (False, '', True), (True, '', True)):
            self.ready(guard, hires)
            if not ready:
                (self.runtime/'ready').unlink()
            for _ in range(2):
                self.shell('usb_volume_check "$1"')
            self.assertEqual((self.read('sets'), self.read('tells')), ([], []), (guard, hires, ready))
        self.ready()
        self.shell('usb_volume_check "$1"')
        self.assertEqual(self.read('sets'), ['30'])

    def test_without_the_guard_volume_and_remote_are_left_alone(self):
        self.active()
        self.ready(guard=False)
        self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('sets'), self.read('tells'), self.started(), self.ours()), ([], [], False, False))
        # The remote was already told while the runtime was starting.
        (self.runtime/'ready').unlink()
        self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('sets'), self.read('told'), self.ours()), (['4'], ['1'], True))
        self.ready(guard=False)
        self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('told'), self.ours()), (['0'], False))

    def test_volume_control_after_a_line_output_starts_low_again(self):
        self.active()
        self.shell('usb_volume_check "$1"')
        self.active(line=True)
        self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('usb_headset'), self.started()), (['30'], False))
        self.active()
        self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('usb_headset'), self.started()), (['4'], True))

    def test_only_while_music_goes_to_a_usb_dac(self):
        for device in ('hdmi', 'bt_a2dp', 'usb_accessory', 'usb_headset hdmi', ''):
            for line in (False, True):
                self.active(line)
                self.state(device=device)
                self.shell('usb_volume_check "$1"', code=1)
                self.assertEqual((self.read('sets'), self.started()), ([], False))

    def test_a_volume_that_could_not_be_set_is_tried_again(self):
        self.state(fails=1)
        for line in (False, True):
            self.active(line)
            self.shell('usb_volume_check "$1"', code=1)
            self.assertFalse(self.started())

    def test_a_volume_that_android_does_not_lower_has_not_started_low(self):
        self.active()
        # lost: it doesn't say what the volume is then.
        for way, level in (('ignored', '15'), ('lost', '')):
            self.state(**{way: 1})
            self.shell('usb_volume_check "$1"', code=1)
            self.assertEqual((self.read('usb_headset'), self.started()), ([level], False))
            (self.base/way).unlink()
        self.state(usb_headset=15)
        self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('usb_headset'), self.started()), (['4'], True))

    # ---- the remote
    def test_the_buttons_leave_the_display_alone_only_with_volume_control(self):
        self.active()
        for _ in range(2):
            self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('told'), self.read('tells')), (['1'], ['2']), 'told once')
        self.active(line=True)
        for _ in range(2):
            self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('told'), self.read('tells')), (['0'], ['2', '0']))

    def test_fire_os_never_told_is_left_alone(self):
        self.active(line=True)
        for told in ('null', '0'):
            self.state(told=told)
            self.shell('usb_volume_check "$1"; usb_remote "$1" 0')
        self.assertEqual(self.read('tells'), [])

    def test_a_hearing_aid_from_before_is_left_alone(self):
        self.state(told=1, real=1)
        for line in (False, True):
            self.active(line)
            for device, code in (('hdmi', 1), ('usb_headset', 0), ('hdmi', 1)):
                self.state(device=device)
                self.shell('usb_volume_check "$1"', code=code)
                self.shell('usb_remote "$1" 0')
        for command in ('usb_volume_restore "$1"', 'usb_volume_switched "$1"'):
            self.config(usb=0)
            self.shell(command)
        self.assertEqual((self.read('told'), self.read('tells'), self.ours()), (['1'], [], False))

    def test_a_hearing_aid_that_came_later_stays(self):
        self.active()
        self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('tells'), self.ours()), (['2'], True))
        self.state(device='hdmi', real=1)
        for _ in range(2):
            self.shell('usb_remote "$1" 0')
        # Taken back once. What Fire OS says after that is its own.
        self.assertEqual((self.read('told'), self.read('tells'), self.ours()), (['1'], ['2', '0'], False))

    def test_taken_back_already_or_not_yet(self):
        self.active()
        self.shell('usb_volume_check "$1"')
        self.state(told=0)  # equipment control has started again
        self.shell('usb_remote "$1" 0')
        self.assertEqual((self.read('tells'), self.ours()), (['2'], False))
        self.shell('usb_remote "$1" 1')
        self.state(deaf=1)
        self.shell('usb_remote "$1" 0', code=1)
        self.assertTrue(self.ours(), 'to try again')
        (self.base/'deaf').unlink()
        self.shell('usb_remote "$1" 0')
        self.assertEqual((self.read('told'), self.ours()), (['0'], False))

    def test_a_remote_that_could_not_be_told_does_not_stop_the_volume(self):
        self.active()
        self.state(deaf=1)
        self.shell('usb_volume_check "$1"')
        self.assertEqual((self.read('usb_headset'), self.started()), (['4'], True))

    # ---- the watcher
    def start(self):
        for name in ('changes', 'plugged'):
            os.mkfifo(self.base/name)
        process = subprocess.Popen(self.command('usb_volume_run "$1"'), env=self.env)
        self.addCleanup(process.wait)
        self.addCleanup(process.terminate)
        return process

    def feed(self, name):
        """Opens one of its two pipes, also if it isn't there to read: the test then fails instead of waiting for it."""
        return os.fdopen(os.open(self.base/name, os.O_RDWR), 'w')

    def until(self, condition, message):
        end = time.time() + 5
        while not condition():
            self.assertLess(time.time(), end, message)
            time.sleep(0.01)

    def checks(self, number, message):
        """After that many looks at the volume in all, and what they led to."""
        self.until(lambda: len(self.read('reads')) >= number, message)
        time.sleep(0.2)
        self.assertEqual(len(self.read('reads')), number, message)

    def quiet(self):
        """Waits until the looks still to come (usb_volume_later) are over, however slow the computer is."""
        reads, since = None, time.time()
        while time.time() < since + 0.5:
            if reads != len(self.read('reads')):
                reads, since = len(self.read('reads')), time.time()
            time.sleep(0.01)

    def test_line_output_goes_back_to_the_top_after_each_button(self):
        self.active(line=True)
        (self.module/'usb-volume').touch()  # from before it was one
        process = self.start()
        with self.feed('changes') as changes, self.feed('plugged') as plugged:
            self.checks(5, 'at the start')
            self.assertEqual(self.read('sets'), ['30'])
            for number, level in enumerate((29, 28, 0), 2):
                self.state(usb_headset=level)
                print(f'[3,30,{level},30,android]', file=changes, flush=True)
                self.until(lambda: self.read('sets') == ['30'] * number, level)
            # Other streams, apps and sound devices are nothing to it, and its own change needs nothing.
            time.sleep(0.2)
            reads = len(self.read('reads'))
            print('[2,5,6,30,android]\n[0,2361,10143,com.amazon.tv.devicecontrolsettings,activity,x]', file=changes, flush=True)
            print('n\t/dev/snd\tpcmC1D0c\nn\t/dev/snd\tcontrolC1\nd\t/dev/snd\tpcmC1D0c', file=plugged, flush=True)
            print('[3,29,30,30,com.android.shell]', file=changes, flush=True)
            self.checks(reads + 1, 'one check')
            self.assertEqual(len(self.read('sets')), 4)
            self.assertEqual(self.read('logcat'), ['-b events -b system -v raw -T 1 -s volume_changed am_proc_start UsbAlsaDevice'])
            self.assertEqual(self.read('tells'), [])
            process.terminate()
            process.wait(5)
        self.assertEqual(list((self.base/'dev').iterdir()), [])
        self.assertEqual(self.record(), self.BEFORE)

    def test_line_output_at_boot_waits_for_the_audio_runtime(self):
        self.active(line=True)
        for name in ('ready', 'usb-guard'):
            (self.runtime/name).unlink()
        self.start()
        with self.feed('changes') as changes, self.feed('plugged') as plugged:
            self.checks(5, 'at the start')
            print('[3,15,14,30,android]', file=changes, flush=True)
            self.checks(6, 'after a button')
            self.assertEqual((self.read('sets'), self.record()), ([], self.BEFORE))
            # Other files of the runtime are nothing to it.
            print(f'n\t{self.runtime}\tevents.fifo\nn\t{self.runtime}\thires-guard', file=plugged, flush=True)
            self.checks(6, 'other files')
            self.ready()
            print(f'n\t{self.runtime}\tready', file=plugged, flush=True)
            self.until(lambda: self.read('sets') == ['30'], 'ready')

    def test_nothing_moves_at_boot_without_a_record(self):
        for line in (True, False):
            with self.subTest(line=line):
                self.tearDown()
                self.temp.cleanup()
                self.setUp()
                self.active(line)
                self.state(unreadable=1)
                process = self.start()
                with self.feed('changes') as changes, self.feed('plugged'):
                    self.checks(19, 'tries for a while')
                    print('[3,15,14,30,android]', file=changes, flush=True)
                    self.checks(20, 'and after a button')
                    self.assertEqual((self.read('sets'), self.read('settings'), self.read('tells'), self.record()), ([], [], [], None))
                    self.assertEqual(self.read('log'), ['-t FireTVAV Could not record the volume of a USB DAC; it stays as it is until that works'])
                    (self.base/'unreadable').unlink()
                    print('[3,14,15,30,android]', file=changes, flush=True)
                    self.until(lambda: self.read('sets') == (['30'] if line else ['4']), 'now it can')
                    self.assertEqual(self.record(), self.BEFORE)
                    process.terminate()
                    process.wait(5)

    def test_disabled_or_removed_in_magisk(self):
        self.active(line=True)
        self.start()
        folder = self.module
        with self.feed('changes') as changes, self.feed('plugged') as plugged:
            self.until(lambda: self.saved() == ['30', 'null'], 'line output')
            for name in ('disable', 'remove'):
                (folder/name).touch()
                print(f'n\t{folder}\t{name}', file=plugged, flush=True)
                # Nothing of the module runs at the next boot, so this is the last time.
                self.until(lambda: self.record() is None, name)
                self.assertEqual((self.saved(), self.read('usb_headset')), (['15', 'null'], ['15']))
                print('[3,15,14,30,android]', file=changes, flush=True)
                time.sleep(0.2)
                self.assertEqual(self.read('usb_headset'), ['15'], 'not held any more')
                # Taken back before that.
                (folder/name).unlink()
                print(f'd\t{folder}\t{name}', file=plugged, flush=True)
                self.until(lambda: self.read('usb_headset') == ['30'] and self.record() == self.BEFORE, 'a line output again')
            # Other files of the module are nothing to it.
            time.sleep(0.2)
            reads = len(self.read('reads'))
            print(f'n\t{folder}\tupdate\nn\t{folder}\tconfig.shAbCdEf', file=plugged, flush=True)
            time.sleep(0.2)
            self.assertEqual((len(self.read('reads')), self.record()), (reads, self.BEFORE))

    def test_a_dac_that_is_there_at_boot_starts_low(self):
        self.active()
        self.state(booting=1, device='hdmi', told=1)
        (self.module/'usb-remote').touch()
        self.start()
        self.until(lambda: len(self.read('sleeps')) > 2, 'waits for the boot')
        self.assertEqual(self.read('reads'), [])
        (self.base/'booting').unlink()
        with self.feed('changes'), self.feed('plugged'):
            # Android takes a moment to send music to it.
            self.until(lambda: len(self.read('reads')) > 2, 'tries again')
            self.assertEqual((self.read('sets'), self.read('tells')), ([], []))
            self.state(device='usb_headset')
            self.until(self.started, 'starts low')
            self.assertEqual((self.read('usb_headset'), self.read('tells')), (['4'], []))

    def test_a_dac_plugged_in_and_out(self):
        self.active()
        cards = self.base/'proc/asound/cards'
        dac, none = cards.read_text(), ' 0 [AMLAUGESOUND   ]: AML-AUGESOUND\n'
        self.state(device='hdmi', told=1)
        (self.module/'usb-remote').touch()  # from before the boot
        cards.write_text(none)
        self.start()
        with self.feed('changes') as changes, self.feed('plugged') as plugged:
            self.until(lambda: self.read('tells') == ['0'], 'the remote is Fire OS\'s without one')
            print('[3,30,29,30,android]', file=changes, flush=True)  # HDMI's volume
            self.checks(5, 'a check after a change')
            self.assertEqual((self.read('sets'), self.read('tells')), ([], ['0']))
            cards.write_text(dac)
            self.state(device='usb_headset')
            print('n\t/dev/snd\tpcmC1D0p', file=plugged, flush=True)
            self.until(lambda: self.read('told') == ['1'] and self.started(), 'plugged in')
            self.assertEqual(self.read('usb_headset'), ['4'])
            self.quiet()
            # From then on the volume is the user's, and a change of it needs nothing.
            reads = len(self.read('reads'))
            self.state(usb_headset=22)
            print('[3,21,22,30,android]', file=changes, flush=True)
            time.sleep(0.2)
            self.assertEqual((len(self.read('reads')), self.read('sets')), (reads, ['4']))
            cards.write_text(none)
            self.state(device='hdmi')
            print('d\t/dev/snd\tpcmC1D0p', file=plugged, flush=True)
            self.until(lambda: self.read('tells') == ['0', '2', '0'], 'unplugged')
            cards.write_text(dac)
            self.state(device='usb_headset')
            print('n\t/dev/snd\tpcmC1D0p', file=plugged, flush=True)
            self.until(lambda: self.read('tells') == ['0', '2', '0', '2'], 'plugged in again')
            self.assertEqual((self.read('usb_headset'), self.read('tells')), (['22'], ['0', '2', '0', '2']))

    def test_an_adapter_with_a_jack(self):
        for line in (False, True):
            with self.subTest(line=line):
                self.tearDown()
                self.temp.cleanup()
                self.setUp()
                self.active(line)
                self.state(device='hdmi')
                process = self.start()
                with self.feed('changes') as changes, self.feed('plugged') as plugged:
                    # The adapter is there, but its jack is empty: music doesn't go to it, however often one looks.
                    self.checks(19, 'an empty jack')
                    print('n\t/dev/snd\tpcmC1D0p', file=plugged, flush=True)
                    self.checks(38, 'an empty jack, plugged in now')
                    self.assertEqual((self.read('sets'), self.read('tells')), ([], []))
                    # Much later, headphones or an amplifier in the jack. Android takes a moment.
                    print('INPUT JACK connected: true\nOUTPUT JACK connected: true', file=changes, flush=True)
                    self.until(lambda: len(self.read('reads')) > 40, 'looks for it')
                    self.state(device='usb_headset')
                    self.until(lambda: self.read('sets') == (['30'] if line else ['4']), 'in use')
                    self.assertEqual(self.read('told'), ['null'] if line else ['1'])
                    time.sleep(0.3)
                    # Out again, with the adapter still there: the remote is Fire OS's again.
                    print('OUTPUT JACK connected: false', file=changes, flush=True)
                    self.state(device='hdmi')
                    self.until(lambda: self.read('tells') == ([] if line else ['2', '0']), 'the jack is empty again')
                    time.sleep(0.3)
                    self.assertEqual(self.read('sets'), ['30'] if line else ['4'])
                    process.terminate()
                    process.wait(5)

    def test_android_notices_later_that_a_dac_is_gone(self):
        self.active()
        self.start()
        with self.feed('changes'), self.feed('plugged') as plugged:
            self.checks(6, 'plugged in')  # the start took two: one more to see that it's low
            self.assertEqual(self.read('told'), ['1'])
            print('d\t/dev/snd\tpcmC1D0p', file=plugged, flush=True)
            self.until(lambda: len(self.read('reads')) == 8, 'still there')
            self.state(device='hdmi')
            self.until(lambda: self.read('told') == ['0'], 'gone')

    def test_equipment_control_is_told_again_when_it_forgets(self):
        self.active()
        self.start()
        with self.feed('changes') as changes, self.feed('plugged'):
            self.checks(6, 'at the start')
            self.assertEqual(self.read('told'), ['1'])
            for number, app in enumerate(('com.amazon.tv.devicecontrol', 'com.android.bluetooth'), 2):
                self.state(told=0)
                time.sleep(0.2)
                self.assertEqual(self.read('told'), ['0'])
                print(f'[0,2361,10143,{app},restart,{app}]', file=changes, flush=True)
                self.until(lambda: self.read('tells') == ['2'] * number, app)
                self.quiet()

    def test_a_dac_that_music_never_goes_to_is_given_up(self):
        self.active()
        self.state(device='bt_a2dp')
        self.shell('usb_volume_settle "$1"')
        self.assertEqual((len(self.read('reads')), self.read('sets'), self.read('tells')), (15, [], []))

    def test_without_a_dac_the_remote_is_fire_os_s_at_once(self):
        self.active()
        self.state(told=1)
        (self.module/'usb-remote').touch()
        (self.base/'proc/asound/cards').write_text(' 0 [AMLAUGESOUND   ]: AML-AUGESOUND\n')
        self.shell('usb_volume_settle "$1"')
        self.assertEqual((self.read('told'), self.read('reads')), (['0'], []))

    def test_nothing_to_watch(self):
        self.shell('usb_volume_run "$1"')
        self.assertEqual((self.read('logcat'), self.read('reads'), self.read('sets'), self.read('tells')), ([], [], [], []))

unittest.main(argv=[__file__], verbosity=2)
