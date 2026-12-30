#!/usr/bin/env python3
"""Run the scripts of the HDCP helper module (hdcp-guard/) against stand-ins for the kernel files and Android tools."""
import hashlib
import os
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
KODI, WHOLPHIN, OTHER = 'org.xbmc.kodi.fel', 'com.github.damontecres.wholphin.fel', 'com.netflix.ninja'
UIDS = {KODI: 10101, WHOLPHIN: 10102, OTHER: 10103}
STUBS = r'''
getprop() {
    case "$1" in
        ro.product.device) cat "$T/device" ;;
        ro.build.fingerprint) cat "$T/fingerprint" ;;
        sys.boot_completed) echo 1 ;;
    esac
}
uname() { cat "$T/kernel"; }
abort() { echo "$*"; exit 1; }
ui_print() { echo "$*"; }
set_perm_recursive() { :; }
pkill() { [ -e "$T/orphan" ] && mv "$T/orphan" "$T/replaced"; }
sync() { :; }
pidof() { cat "$T/mediadrm"; }
dumpsys() { case "$3" in audio) cat "$T/sound"; [ ! -e "$T/slow" ] || echo 9999.00 1.00 > "$T/uptime" ;; *) cat "$T/front" ;; esac; }
stat() { cat "$T/uid/${3##*/}"; }
insmod() {
    echo load >> "$T/calls"
    [ ! -e "$T/broken" ] || return 1
    mkdir "$T/params"; : > "$T/params/seen"; echo ' closed=0 ' > "$T/params/state"
}
rmmod() { echo unload >> "$T/calls"; mv "$T/params" "$T/unloaded$(date +%N)"; }
sleep() { [ ! -e "$T/slow" ] || echo 1234.56 1.00 > "$T/uptime"; command sleep 0.05; }
'''
# A program of its own, because a shell function would keep the script's lock open.
SOUND = '''#!/bin/sh
echo sound >> "$T/helpers"
while [ -d "$T/params" ]; do sleep 0.05; done
'''
STAND_INS = (('/dev/firetv-av-hdcp', 'dev'), ('/data/adb/magisk/busybox ', ''),
             ('/sys/module/hdcp_guard/parameters', 'params'), ('/sys/module/hdcp_guard', 'params'),
             ('/proc/uptime', 'uptime'), ('/sys/kernel/debug/binder/proc', 'binder'),
             ('/sys/class/switch', 'switch'), ('/data/data', 'apps'))
CUT_OFF = "\n*** SERVICE 'x' DUMP TIMEOUT (2000ms) EXPIRED ***\n"      # dumpsys still returns 0


def resumed(*packages):
    return ''.join(f'    mResumedActivity: ActivityRecord{{1 u0 {p}/.Main t1}}\n' for p in packages)


def playing(*packages):
    return '  players:\n' + ''.join(
        f'  ID:{n} -- type:android.media.AudioTrack -- u/pid:{uid}/{uid - 10000} -- state:'
        f'{"started" if p in packages else "paused"} -- attr:x\n' for n, (p, uid) in enumerate(UIDS.items()))


class Cube:
    def __init__(self, tmp):
        self.tmp, self.params = tmp, tmp/'params'
        for folder in ('binder', 'uid', 'apps', 'switch/hdmi', 'switch/hdcp'):
            (tmp/folder).mkdir(parents=True)
        self.set('device', 'gazelle\n')
        self.set('fingerprint', 'Amazon/gazelle/gazelle:9/PS7718.5826N/1:user/amz-p,release-keys\n')
        self.set('kernel', '5.4.125-ab35\n')
        self.set('uptime', '1234.56 1.00\n')
        self.set('switch/hdmi/state', '1\n')
        self.set('switch/hdcp/state', '0\n')
        self.set('mediadrm', '77\n')
        self.set('front', resumed(KODI))
        self.set('sound', playing(KODI))
        self.drm()
        self.set('uid/55', '1000\n')    # a system process always holds one
        for name, uid in UIDS.items():
            (tmp/'apps'/name).touch()
            self.set(f'uid/{name}', f'{uid}\n')
            self.set(f'uid/{uid - 10000}', f'{uid}\n')      # a process of the app, PID 101 to 103
        for name in ('module.prop', 'firmware.sh'):
            self.set(name, (ROOT/'hdcp-guard'/name).read_text())
        for name in ('hdcp-guard.sh', 'customize.sh', 'service.sh', 'action.sh'):
            script = (ROOT/'hdcp-guard'/name).read_text()
            assert name not in ('service.sh', 'action.sh') or '/data/adb/magisk/busybox sh "$MODDIR/hdcp-guard.sh"' in script
            for real, stand_in in STAND_INS:
                script = script.replace(real, f'{tmp}/{stand_in}' if stand_in else '')
            self.set(name, f'T={tmp}\n{STUBS}\n{script}')
        self.set('app_process', SOUND)
        (tmp/'app_process').chmod(0o755)
        self.calls = tmp/'calls'
        self.calls.touch()
        self.start()

    def run(self, name, run=subprocess.Popen, **more):
        env = {**os.environ, 'T': str(self.tmp), 'PATH': f'{self.tmp}:{os.environ["PATH"]}', **more.pop('env', {})}
        return run(['sh', str(self.tmp/name)], stdout=subprocess.PIPE, text=True, env=env, **more)

    def start(self):
        self.process = self.run('hdcp-guard.sh')

    def finished(self, name, **env):
        done = self.run(name, subprocess.run, env=env, timeout=20)
        return done.returncode, done.stdout

    def set(self, name, text):
        # Replaced whole, so that the script never reads half a file.
        (self.tmp/'new').write_text(text)
        (self.tmp/'new').rename(self.tmp/name)

    def drm(self, *pids):
        self.set('binder/77', 'proc 77\n  node 1: u0 c0 hs 1 hw 1 ls 0 lw 0 is 1 iw 1 tr 1 proc '
                 + ' '.join(map(str, (55, *pids))) + '\n')

    def read(self, path):
        try:
            return (self.tmp/path).read_text().strip()
        except FileNotFoundError:
            return None

    def expect(self, path, value):
        for _ in range(500):
            if self.read(path) == value:
                return
            time.sleep(.02)
        raise AssertionError(f'{path}: expected {value!r}, have {self.read(path)!r}')

    def ended(self):
        self.process.wait(timeout=8)
        return self.read('dev.state')


def cube(check):
    with tempfile.TemporaryDirectory() as tmp:
        c = Cube(Path(tmp))
        try:
            check(c)
        finally:
            c.process.kill()
            c.process.wait()


def reports(c):
    """Only an allowed player, alone in front, with HDCP down and no DRM of its own is ever reported."""
    good = {'front': resumed(KODI), 'switch/hdcp/state': '0\n', 'switch/hdmi/state': '1\n', 'mediadrm': '77\n',
            'sound': playing(KODI)}
    c.expect('params/seen', '123456')
    assert (c.tmp/'hdcp-guard.trial').exists()
    for name, text in (
            ('front', resumed(OTHER)), ('front', resumed(KODI, OTHER)), ('front', ''),
            ('front', resumed(KODI) + '  mode=pinned\n'), ('front', resumed(KODI + 'x')), ('front', resumed('x' + KODI)),
            ('switch/hdcp/state', '1\n'), ('switch/hdmi/state', '0\n'), ('mediadrm', '\n'), ('mediadrm', '78\n'),
            ('sound', ''), ('front', resumed(KODI) + CUT_OFF), ('sound', playing(KODI) + CUT_OFF)):
        c.set(name, text)
        c.expect('params/seen', '0')
        c.set(name, good[name])
        c.expect('params/seen', '123456')
    c.drm(101)
    c.expect('params/seen', '0')
    c.drm(103)      # another app may hold DRM in the background, but not play sound meanwhile
    c.expect('params/seen', '123456')
    c.set('sound', playing(KODI, OTHER))
    c.expect('params/seen', '0')
    c.drm()
    c.expect('params/seen', '123456')
    c.set('sound', playing(KODI))
    c.drm(999)      # a holder that cannot be identified
    c.expect('params/seen', '0')
    c.drm()
    c.expect('params/seen', '123456')
    (c.tmp/f'uid/{WHOLPHIN}').rename(c.tmp/'uid/lost')      # installed, but its UID cannot be read
    c.expect('params/seen', '0')
    (c.tmp/f'apps/{WHOLPHIN}').unlink()                     # not installed
    c.expect('params/seen', '123456')
    (c.tmp/'uid/lost').rename(c.tmp/f'uid/{WHOLPHIN}')
    (c.tmp/f'apps/{WHOLPHIN}').touch()
    c.set('front', resumed(WHOLPHIN))
    c.drm(102)
    c.expect('params/seen', '0')
    c.drm()
    c.expect('params/seen', '123456')
    c.expect('hdcp-guard.trial', None)      # the load was fine
    (c.tmp/'slow').touch()                   # lookups that take long do not make a report look newer
    seen = set()
    for _ in range(50):
        seen.add(c.read('params/seen'))
        time.sleep(.01)
    assert '123456' in seen and '999900' not in seen, seen


def switching(c):
    """Off: disarmed, then unloaded, but not while the picture still needs the module."""
    c.expect('dev.state', 'active')
    c.set('params/state', ' closed=1 ')
    (c.tmp/'disable').touch()
    c.expect('dev.state', 'stopping')
    c.expect('params/seen', '0')
    c.expect('params/arm', '0')
    time.sleep(.3)
    assert c.read('calls') == 'load'
    # On again before that: the same script carries on.
    (c.tmp/'disable').unlink()
    c.expect('dev.state', 'active')
    c.expect('params/arm', '1')
    c.expect('params/seen', '123456')
    c.set('params/state', ' closed=0 ')
    (c.tmp/'remove').touch()
    assert c.ended() == 'off' and c.read('calls') == 'load\nunload'
    assert not (c.tmp/'hdcp-guard.trial').exists()


def only_one(c):
    """A second script gives up while the first one runs."""
    c.expect('params/seen', '123456')
    with c.run('hdcp-guard.sh') as second:
        try:
            assert second.wait(timeout=5) == 0
        finally:
            second.kill()
    assert c.process.poll() is None and c.read('calls') == 'load' and c.read('params/seen') == '123456'


def disarm_times_out(c):
    c.expect('dev.state', 'active')
    (c.params/'arm').unlink()
    (c.params/'arm').mkdir()        # writing fails
    (c.tmp/'disable').touch()
    c.expect('dev.state', 'stopping')
    time.sleep(.3)
    assert c.read('calls') == 'load' and c.read('params/seen') == '0'
    (c.params/'arm').rmdir()
    assert c.ended() == 'off' and c.read('calls') == 'load\nunload'


def crash(c):
    """A load that takes the Cube down is not repeated at the next boot."""
    c.expect('params/seen', '123456')
    c.process.kill()
    c.process.wait()
    assert (c.tmp/'hdcp-guard.trial').exists()
    c.params.rename(c.tmp/'before-reboot')
    c.start()
    assert c.ended() == 'crashed' and c.read('calls') == 'load'


def killed(c):
    """Action replaces a killed script and its sound helper. The module stays loaded, and on trial."""
    c.expect('params/seen', '123456')
    c.process.kill()
    c.process.wait()
    (c.tmp/'orphan').touch()
    # Its last command still holds the lock for a moment, and the state still says active.
    with subprocess.Popen(['flock', str(c.tmp/'dev.lock'), 'sleep', '.1']):
        time.sleep(.05)
        assert c.finished('action.sh') == (0, 'The helper is running.\n')
    c.expect('helpers', 'sound\nsound')
    assert (c.tmp/'replaced').exists() and (c.tmp/'hdcp-guard.trial').exists() and c.read('calls') == 'load'
    c.set('uptime', '1300.00 1.00\n')
    c.expect('params/seen', '130000')
    (c.tmp/'disable').touch()
    c.expect('dev.state', 'off')


def ending(c):
    """Action also starts the helper when the previous script is only just finishing."""
    c.expect('dev.state', 'active')
    (c.tmp/'disable').touch()
    assert c.ended() == 'off'
    (c.tmp/'disable').unlink()
    with subprocess.Popen(['flock', str(c.tmp/'dev.lock'), 'sleep', '.1']):
        time.sleep(.05)
        assert c.finished('action.sh') == (0, 'The helper is running.\n')
    (c.tmp/'disable').touch()
    c.expect('dev.state', 'off')


def late_load(c):
    """A module that was loaded while Action waited for the lock keeps its trial."""
    c.expect('dev.state', 'active')
    (c.tmp/'disable').touch()
    assert c.ended() == 'off'
    (c.tmp/'disable').unlink()
    with subprocess.Popen(['flock', str(c.tmp/'dev.lock'), 'sleep', '.1']):
        time.sleep(.03)
        waiting = c.run('action.sh')
        time.sleep(.03)
        next(c.tmp.glob('unloaded*')).rename(c.params)
        (c.tmp/'hdcp-guard.trial').touch()
    assert waiting.communicate(timeout=20)[0] == 'The helper is running.\n'
    assert (c.tmp/'hdcp-guard.trial').exists() and c.read('calls') == 'load\nunload'
    (c.tmp/'disable').touch()
    c.expect('dev.state', 'off')


def ended_by_signal(c):
    c.expect('params/seen', '123456')
    c.process.terminate()
    c.process.wait(timeout=8)
    assert c.read('params/seen') == '0'


def refused(c):
    c.expect('dev.state', 'active')
    (c.tmp/'disable').touch()
    c.ended()
    (c.tmp/'disable').unlink()
    (c.tmp/'broken').touch()
    c.start()
    assert c.ended() == 'failed' and not (c.tmp/'hdcp-guard.trial').exists()
    (c.tmp/'broken').unlink()
    (c.tmp/'binder').rename(c.tmp/'no-binder')      # the DRM lookup would not work
    c.start()
    assert c.ended() == 'failed'
    (c.tmp/'no-binder').rename(c.tmp/'binder')
    c.set('kernel', '5.4.125-ab36\n')      # after a system update
    c.start()
    assert c.ended() == 'failed' and c.read('calls') == 'load\nunload\nload'


def install(c):
    """Only on the one supported firmware, with an intact payload, and with the warnings."""
    def payload():
        c.set('payload.sha256', ''.join(f'{hashlib.sha256((c.tmp/n).read_bytes()).hexdigest()}  {n}\n'
                                        for n in ('module.prop', 'firmware.sh', 'hdcp-guard.sh')))

    def attempt(boot='true'):
        return c.finished('customize.sh', MODPATH=str(c.tmp), BOOTMODE=boot)
    payload()
    code, text = attempt()
    assert code == 0 and 'EXPERIMENTAL' in text and 'unencrypted' in text and 'Reboot to apply' in text
    assert attempt('false')[0] == 1
    for name, other in (('device', 'karat\n'), ('kernel', '5.4.125-ab36\n'),
                        ('fingerprint', 'Amazon/gazelle/gazelle:9/PS7717.5746N/1:user/amz-p,release-keys\n')):
        good = (c.tmp/name).read_text()
        c.set(name, other)
        code, text = attempt()
        assert code == 1 and 'PS7718.5826N only' in text, name
        c.set(name, good)
    c.set('payload.sha256', '0' * 64 + '  module.prop\n')
    assert attempt()[0] == 1


def action(c):
    """The Action button leaves a running helper alone, and starts one that crashed or was switched off."""
    c.expect('params/seen', '123456')
    assert c.finished('action.sh') == (0, 'The helper is running.\n')
    assert c.read('calls') == 'load' and c.process.poll() is None
    c.process.kill()
    c.process.wait()
    c.params.rename(c.tmp/'before-reboot')
    c.start()
    assert c.ended() == 'crashed'
    assert c.finished('action.sh') == (0, 'The helper is running.\n')
    c.expect('params/seen', '123456')
    (c.tmp/'disable').touch()
    c.expect('dev.state', 'off')
    for marker in ('disable', 'remove'):
        (c.tmp/marker).touch()
        code, text = c.finished('action.sh')
        assert code == 1 and 'Switch the module on' in text
        (c.tmp/marker).unlink()
    c.set('kernel', '5.4.125-ab36\n')
    code, text = c.finished('action.sh')
    assert code == 1 and 'unsupported firmware' in text and c.read('calls') == 'load\nload\nunload'


def boot(c):
    c.expect('dev.state', 'active')
    (c.tmp/'disable').touch()
    c.ended()
    (c.tmp/'disable').unlink()
    c.finished('service.sh')
    c.expect('dev.state', 'active')
    (c.tmp/'module.prop').unlink()      # Magisk deleted the module
    c.expect('dev.state', 'off')


for check in (reports, switching, only_one, disarm_times_out, crash, killed, ending, late_load, ended_by_signal, refused, install, action, boot):
    cube(check)
print('PASS: the scripts of the HDCP helper module (not the kernel module, Android or Magisk)')
