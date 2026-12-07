#!/usr/bin/env python3
"""Check a built ZIP after Magisk removes installer-only root files."""
import hashlib
from pathlib import Path
import sys
import zipfile

with zipfile.ZipFile(sys.argv[1]) as archive:
    files = {name: archive.read(name) for name in archive.namelist()}
assert not any('__pycache__' in name or name.endswith(('.pyc', '.pyo', '.DS_Store')) for name in files)
assert 'skip_mount' not in files, 'Karat requires the Magisk overlay'
assert b'SKIPMOUNT=true' not in files['customize.sh']
assert b'id=firetv_passthrough\n' in files['module.prop']
manifest = dict((name, digest) for digest, name in
                (line.split(maxsplit=1) for line in files['payload.sha256'].decode().splitlines()))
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
             'bin/gazelle-hdmi-profiles.dex', 'src/karat.js', 'src/gazelle-dsp.js', 'src/gazelle-truehd.js', 'module.prop',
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

# The Action menu controls MVC and AC-4 independently.
action = files['action.sh']
assert b'ENABLE_MVC3D' in action and b'HIDE_AC4_DECODER' in action
for forbidden in (b'supervise', b'display/mode', b'amhdmitx', b'am start', b'settings put', b'setprop'):
    assert forbidden not in action, forbidden
print('PASS: the Action menu offers MVC and AC-4')

# Boot options are independent and leave the display alone.
early = files['post-fs-data.sh']
assert b'ENABLE_MVC3D' in early and b'sepolicy.rule' in early
for forbidden in (b'insmod', b'display/mode', b'amhdmitx', b'am start', b'settings put', b'setprop'):
    assert forbidden not in early, forbidden
assert b'HIDE_AC4_DECODER=0' in files['config.sh'] and b'scripts/hide-ac4.sh' in early
print('PASS: early boot options leave display and player settings alone')

assert b"correctGazelleTruehd(hal, hooks" in files["runtime.js"]
assert b"correctGazelleTruehd" not in files["runtime-karat.js"]

for line in files['src/karat-audio-profiles.sha256'].decode().splitlines():
    digest, name = line.split()
    assert hashlib.sha256(files[name]).hexdigest() == digest, name
print('PASS: Karat profile helper source and DEX match their build manifest')
