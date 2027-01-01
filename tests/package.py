#!/usr/bin/env python3
"""Check a built ZIP after Magisk removes installer-only root files."""
import hashlib
from pathlib import Path
import re
import sys
import zipfile

def check_layout(files, module):
    # The checkout has separate module trees. Magisk sees each at the ZIP root.
    source = Path(__file__).resolve().parents[1] / 'modules' / module
    assert not any(name.startswith('modules/') or name.endswith('.mod.c') for name in files)
    for name in ('module.prop', 'config.sh', 'post-fs-data.sh'):
        assert files[name] == (source / name).read_bytes(), name
    if module == 'main':
        for name in ('action.sh', 'service.sh', 'verify-firmware.sh'):
            assert files[name] == (source / name).read_bytes(), name
    else:
        assert files['zygisk/armeabi-v7a.so'] == (source / 'zygisk/armeabi-v7a.so').read_bytes()


def check_installer(files):
    for name in ('payload.sha256', 'config.sh'):
        digest = hashlib.sha256(files[name]).hexdigest()
        assert f'{digest}  {name}'.encode() in files['customize.sh'], name
        assert f'  {name}\n'.encode() not in files['payload.sha256'], name

with zipfile.ZipFile(sys.argv[1]) as archive:
    files = {name: archive.read(name) for name in archive.namelist()}
assert not any('__pycache__' in name or name.endswith(('.pyc', '.pyo', '.DS_Store')) for name in files)
check_installer(files)
check_layout(files, 'main')
assert 'skip_mount' not in files, 'Karat requires the Magisk overlay'
assert b'SKIPMOUNT=true' not in files['customize.sh']
assert b'id=firetv_passthrough\n' in files['module.prop']
manifest = dict((name, digest) for digest, name in
                (line.split(maxsplit=1) for line in files['payload.sha256'].decode().splitlines()))
for key in (b'DISABLE_DEBLOCKING', b'ENABLE_TEMPORAL_NR', b'ENABLE_SHARPENING', b'DISABLE_EDGE_SMOOTHING',
            b'ENABLE_CHROMA_POSITION', b'ENABLE_PROGRESSIVE_BYPASS', b'ENABLE_PROGRESSIVE_BYPASS_1080P',
            b'ENABLE_HORIZONTAL_CHROMA', b'ENABLE_COLOR_FILTER_BYPASS', b'ENABLE_DVD_COLOR', b'ENABLE_FULL_HDR10_DEPTH', b'ENABLE_FULL_AV1_DEPTH', b'ENABLE_DV_BLACK_LEVEL',
            b'ENABLE_DV_FILM_LEVELS', b'ENABLE_DV_LEVEL6'):
    assert key + b'=0' in files['config.sh'] and key in files['customize.sh']
# Native-rate PCM is off by default and kept across updates.
assert b'\nENABLE_NATIVE_RATE_PCM=0\n' in files['config.sh'] and b'ENABLE_NATIVE_RATE_PCM' in files['customize.sh']
assert b'\nENABLE_VC1_DECODER=0\n' in files['config.sh'] and b'ENABLE_VC1_DECODER' in files['customize.sh']
assert b'\nENABLE_HDMI_INPUT_48K=0\n' in files['config.sh'] and b'ENABLE_HDMI_INPUT_48K' in files['customize.sh']
assert b'\nENABLE_USB_DIRECT=0\n' in files['config.sh'] and b'ENABLE_USB_DIRECT' in files['customize.sh']
assert b'\nUSB_VOLUME_CONTROL=1\n' in files['config.sh'] and b'USB_VOLUME_CONTROL' in files['customize.sh']
# No Zygisk library: Magisk skips a module with a zygisk folder while Zygisk is off. It is the companion's.
assert b'zygisk' not in files['customize.sh']
assert not any(name.startswith('zygisk/') or 'pcmfloat' in name or 'pcm-float' in name for name in files)
for name in ('README.md', 'customize.sh'):
    assert name in files, f'Missing archive file: {name}'
    assert name not in manifest, f'Magisk removes {name}'
    del files[name]

def valid(payload):
    return all(name in payload and hashlib.sha256(payload[name]).hexdigest() == digest
               for name, digest in manifest.items())

assert valid(files), 'Post-install payload verification failed'
for name in ('service.sh', 'runtime.js', 'bin/frida-inject', 'verify-firmware.sh',
             'runtime-karat.js', 'bin/karat-audio-profiles.dex', 'src/KaratAudioProfiles.java',
             'src/karat-audio-profiles.sha256', 'src/karat-mode.js', 'src/karat-capabilities.js',
             'bin/libfiretvav_iecpos.so', 'src/iec-position/iecpos.c', 'src/iec-position/stream.c',
             'src/gazelle-iec-position.js', 'licenses/tesseract-iec-position-MIT.txt',
             'scripts/native-rate-pcm.sh', 'scripts/usb-direct.sh', 'src/gazelle-usb-direct.js', 'src/usb-volume.c',
             'bin/gazelle-hdmi-profiles.dex', 'src/karat.js', 'src/gazelle-dsp.js', 'src/gazelle-truehd.js', 'src/gazelle-hires-ports.js', 'module.prop',
             'scripts/dolby-service.sh', 'scripts/dts-service.sh',
             'video/service.sh', 'video/fel-service.sh', 'video/build-inputs.json',
             'video/fel/ps7702/dvfel.ko', 'video/fel/ps7713/dvfel.ko', 'video/fel/ps7714_5503/dvfel.ko', 'video/fel/ps7714_5506/dvfel.ko', 'video/fel/ps7714_5507/dvfel.ko', 'video/fel/ps7715/dvfel.ko', 'video/fel/ps7712/dvfel.ko', 'video/fel/ps7711/dvfel.ko', 'video/fel/ps7717/dvfel.ko', 'video/fel/ps7717_5746/dvfel.ko', 'video/fel/ps7718/dvfel.ko',
             'scripts/recovery.sh', 'scripts/legacy.sh', 'scripts/patch_karat_aparam.sh', 'firmware/ps7688.sha256', 'firmware/ps7713.sha256', 'firmware/ps7715.sha256', *[n for n in files if n.startswith('firmware/karat-') and n.endswith('.sha256')]):
    assert name in manifest, f'Critical payload not covered: {name}'
    damaged = dict(files)
    damaged[name] += b'corruption'
    assert not valid(damaged), f'Corruption not detected: {name}'
assert 'third_party/frida/README.md' in manifest, 'Nested documentation should remain covered'
print('PASS: Magisk cleanup survives; modified service, agent and injector fail verification')

assert b'installDolbyIecPosition(hal, hooks' in files['runtime.js']
assert b'libfiretvav_iecpos.so' not in files['runtime-karat.js']
assert b'correctGazelleDspReference(hal, hooks' in files['runtime.js']
assert b'correctGazelleDspReference' not in files['runtime-karat.js']

assert b'retainKaratBypass(hal, hooks' in files['runtime-karat.js']
assert b'retainKaratBypass' not in files['runtime.js']

assert b'retainKaratDolbyCapabilities(hal, hooks' in files['runtime-karat.js']
assert b'retainKaratDolbyCapabilities' not in files['runtime.js']

assert b'ENABLE_HDR' not in files['config.sh']
assert b'supervise.sh' not in files['video/service.sh']
for name in files:
    assert not name.startswith(('src/video/', 'video/link/', 'video/sinks/', 'third_party/frida-java-bridge/')), name
    assert name not in ('uninstall.sh', 'video/classes.dex', 'video/guard-template.js', 'video/supervise.sh'), name
print('PASS: audio/FEL package excludes the HDR controller and display-switching payloads')

# The APK is a regular system app bundled only on the Cube. Its bridge accepts
# a fixed vocabulary and reads preferences through the root-only provider.
assert b'package="net.signde.firetvav"' in files['settings-app/AndroidManifest.xml']
assert b'android:authorities="net.signde.firetvav.bridge"' in files['settings-app/AndroidManifest.xml']
assert b'net.signde.firetvav/.SettingsActivity' in files['action.sh']
assert b'pkg=net.signde.firetvav\n' in files['scripts/settings-watch.sh']
assert b'/system/app/FireTVAV/FireTVAV.apk' in files['scripts/settings-watch.sh']
assert b'content://net.signde.firetvav.bridge' in files['scripts/settings-event.sh']
# Fire TV AV switches native-rate PCM in this module's config and the mono and hi-res output settings in the companion's.
bridge = files['scripts/settings-event.sh']
assert b'pcm[01]|mono[01]|handoff[01]' in bridge
assert b's/^ENABLE_NATIVE_RATE_PCM=.*/ENABLE_NATIVE_RATE_PCM=${command#pcm}/" "$MODDIR/config.sh"' in bridge
assert b's/^MONO_MOVIE_CENTER=.*/MONO_MOVIE_CENTER=${command#mono}/" "$companion/config.sh"' in bridge
assert b's/^HIRES_HANDOFF=.*/HIRES_HANDOFF=${command#handoff}/" "$companion/config.sh"' in bridge
assert b'companion=${MODDIR%/*}/firetv_native_pcm' in bridge
assert b'getevent' not in files['action.sh']
assert b'HIDE_REMOTE_PROMPT=0' in files['config.sh']
assert b'ENABLE_AUDIO_OVERLAY=0' in files['config.sh']
assert 'scripts/audio-overlay.sh' in manifest
for script in ('scripts/settings-watch.sh', 'scripts/settings-event.sh'):
    assert b'/data/adb/magisk/busybox sh "$MODDIR/scripts/audio-overlay.sh"' in files[script]
assert b'overlay[01]' in files['scripts/settings-event.sh']
assert b'ENABLE_AUDIO_OVERLAY=1' in files['scripts/settings-watch.sh']
for line in files['src/overlay/build.sha256'].decode().splitlines():
    digest, name = line.split()
    assert name in manifest and hashlib.sha256(files[name]).hexdigest() == digest, name
assert 'scripts/picture.sh' in manifest
assert 'scripts/chroma.sh' in manifest
root = Path(__file__).resolve().parents[1]
guides = {p.relative_to(root).as_posix() for p in (root / 'docs').rglob('*.md') if p.is_file()}
# Build instructions still live at the ZIP root for offline users.
guides.remove('docs/BUILDING.md')
assert 'BUILDING.md' in manifest
assert guides == {name for name in files if name.startswith('docs/')}, 'package Markdown guides only'
assert guides <= manifest.keys(), guides - manifest.keys()
assert not any(name.startswith('site/') for name in files)
assert 'docs/CHROMA-INTERFACE.md' in manifest
assert b'pm list packages' not in files['scripts/chroma.sh']
assert b'chmod 222 "$node"' in files['scripts/chroma.sh']
assert b'__ratelimit(&starts)' in files['src/chroma/ftav_chroma.c']
assert 'src/chroma/ftav_chroma.c' in manifest
for name in ('scripts/hchroma.sh', 'src/hchroma/ftav_hchroma.c', 'video/hchroma/ps7718/ftav_hchroma.ko',
             'scripts/dvdcolor.sh', 'src/dvdcolor/ftav_dvdcolor.c', 'video/dvdcolor/ps7718/ftav_dvdcolor.ko',
             'scripts/hdr10.sh', 'src/hdr10/ftav_hdr10.c', 'video/hdr10/ps7718/ftav_hdr10.ko',
             'scripts/av1.sh', 'src/av1/ftav_av1.c', 'video/av1/ps7718/ftav_av1.ko',
             'scripts/dvblack.sh', 'src/dvblack/ftav_dvblack.c', 'video/dvblack/ps7718/ftav_dvblack.ko'):
    assert name in manifest, name
assert 'scripts/dv-levels.sh' in manifest
assert 'docs/DV-LEVELS-INTERFACE.md' in manifest
assert b'chmod 222 "$node"' in files['scripts/dv-levels.sh']
assert 'src/dvlevels/dv_levels.h' in manifest and 'src/dvlevels/ftav_dvlevels.c' in manifest
assert b'dvl[01]|dvbars[01]|dvmenu[01]|dvsubs[01]|dvcrop[01]|dvsix[01]' in files['scripts/settings-event.sh']
assert 'video/dvlevels/ps7718/ftav_dvlevels.ko' in manifest
assert b'/parameters/dim_cfg' not in files['scripts/chroma.sh']
assert b'ENABLE_CHROMA_POSITION' in files['scripts/settings-event.sh']
assert b'ENABLE_PROGRESSIVE_BYPASS' in files['scripts/settings-event.sh']
assert b'skiphd[01]' in files['scripts/settings-event.sh'] and b'skipcnf[01]' in files['scripts/settings-event.sh']
for name in manifest:
    if name.startswith('video/fel/') and name.endswith('/dvfel.ko'):
        assert name.replace('/fel/', '/chroma/').replace('dvfel.ko', 'ftav_chroma.ko') in manifest
assert b'pq_boot' in files['scripts/settings-watch.sh']
assert b'nr_debug' not in files['scripts/picture.sh']
assert b'/amvecm/reg' not in files['scripts/picture.sh']
assert 'bin/FireTVAV.apk' in manifest
# Native-rate PCM: never set at boot; the runtime sets it once the hi-res port guard is in, and puts it back at its
# end, at exit and, if that failed, before the next attach.
assert b'highresaudio' not in files['post-fs-data.sh']
assert b'. "$MODDIR/scripts/native-rate-pcm.sh"' in files['scripts/dts-service.sh']
assert b'native_pcm_event "$MODDIR" "$STATE" "$line"' in files['scripts/dts-service.sh']
assert b'pcm_note=$(native_pcm_stop "$STATE")' in files['scripts/dts-service.sh']
assert files['scripts/dts-service.sh'].count(b'    stop_native_pcm\n') == 3
assert b'native_pcm_off' not in files['scripts/dts-service.sh']
assert b'NATIVE_PCM_PROP=highresaudio.enable\n' in files['scripts/native-rate-pcm.sh']
assert b'resetprop -n "$NATIVE_PCM_PROP" 1' in files['scripts/native-rate-pcm.sh']
for line in files['settings-app/build.sha256'].decode().splitlines():
    digest, name = line.split()
    assert hashlib.sha256(files[name]).hexdigest() == digest, name
provider = files['settings-app/src/net/signde/firetvav/SettingsBridge.java']
assert b'if (Binder.getCallingUid() != 0)' in provider
# Adding or reordering controls must not change the updater's choice of ZIPs.
updater = files['settings-app/src/net/signde/firetvav/UpdateActivity.java']
assert b'--extra "updateMode:s:$update_mode"' in bridge
assert b'extras.getString("updateMode")' in provider
assert b'getString("updateMode"' in updater and b'getString("state"' not in updater
assert b'resetprop -n' in files['scripts/remote-prompt.sh']
print('PASS: settings APK, boot default and root-only settings bridge')

# Boot options are independent and leave the display alone.
early = files['post-fs-data.sh']
assert b'ENABLE_MVC3D' in early and b'sepolicy.rule' in early
for forbidden in (b'insmod', b'display/mode', b'amhdmitx', b'am start', b'settings put', b'setprop'):
    assert forbidden not in early, forbidden
assert b'HIDE_AC4_DECODER=0' in files['config.sh'] and b'scripts/hide-ac4.sh' in early
# After the AC-4 change, as both change the codec list, and before anything that can end the script.
assert early.index(b'scripts/hide-ac4.sh') < early.index(b'scripts/vc1.sh') < early.index(b'sepolicy.rule" ] || exit 0')
assert b'vc1/starting' in files['service.sh'] and 'scripts/vc1.sh' in manifest
# Only lists of changed bytes, never the libraries.
for name in files:
    if name.startswith('src/vc1/'):
        assert name.endswith('.patch') and len(files[name]) < 4096 and b'\r' not in files[name], name
        assert all(re.fullmatch(rb'#.*|need /\S+ [0-9a-f]{64}|file /\S+ [0-9a-f]{64} [0-9a-f]{64}|'
                                rb'edit \d+ [0-9a-f]+ [0-9a-f]+', line) for line in files[name].splitlines()), name
print('PASS: early boot options leave display and player settings alone')

assert b"correctGazelleTruehd(hal, hooks" in files["runtime.js"]
assert b"correctGazelleTruehd" not in files["runtime-karat.js"]
assert b"guardGazelleHiresPorts(hal, hooks" in files["runtime.js"]
assert b"guardGazelleHiresPorts" not in files["runtime-karat.js"]
assert b"guardGazelleUsbDirect(hooks" in files["runtime.js"] and b"USB_VOLUME_SOURCE" in files["runtime.js"]
assert b"guardGazelleUsbDirect" not in files["runtime-karat.js"]
# Direct USB output: before anything that can end the early script.
assert early.index(b'usb_direct_start') < early.index(b'sepolicy.rule" ] || exit 0')

for line in files['src/karat-audio-profiles.sha256'].decode().splitlines():
    digest, name = line.split()
    assert hashlib.sha256(files[name]).hexdigest() == digest, name
print('PASS: Karat profile helper source and DEX match their build manifest')

# The Zygisk companion, built next to the main module.
main = Path(sys.argv[1])
companion = main.with_name(main.name.replace('firetv-av-v', 'firetv-av-native-pcm-v'))
with zipfile.ZipFile(companion) as archive:
    extra = {name: archive.read(name) for name in archive.namelist()}
check_installer(extra)
check_layout(extra, 'native-pcm')
assert b'id=firetv_native_pcm\n' in extra['module.prop']
version = re.compile(rb'^version=.*$', re.M)
assert version.search(extra['module.prop']).group() == version.search(files['module.prop']).group()
for name in (b'MONO_MOVIE_CENTER', b'HIRES_HANDOFF'):
    assert b'\n' + name + b'=0\n' in extra['config.sh'] and name in extra['customize.sh'], name
assert b'gazelle' in extra['customize.sh'] and b'ENABLE_NATIVE_RATE_PCM=1' in extra['post-fs-data.sh']
assert not any(name.startswith('system/') for name in extra)
payload = dict((name, digest) for digest, name in
               (line.split(maxsplit=1) for line in extra['payload.sha256'].decode().splitlines()))
for name in ('zygisk/armeabi-v7a.so', 'post-fs-data.sh', 'module.prop', 'src/pcm-float/pcm_float.cpp'):
    assert payload[name] == hashlib.sha256(extra[name]).hexdigest(), name
built = dict(reversed(line.split()) for line in extra['src/pcm-float/build.sha256'].decode().splitlines())
assert 'zygisk/armeabi-v7a.so' in built
for name, digest in built.items():
    assert hashlib.sha256(extra[name]).hexdigest() == digest, name
print('PASS: Zygisk companion carries the pinned library, defaults to left and right and no handoff, needs Native-rate PCM on')
