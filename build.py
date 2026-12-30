#!/usr/bin/env python3
"""Build the combined Fire TV AV module with a pinned Frida runtime."""
from pathlib import Path
import hashlib
import shutil
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parent

def sha(data):
    return hashlib.sha256(data).hexdigest()

def require_hash(data, expected, label):
    actual = sha(data)
    if actual != expected:
        raise ValueError(f"{label}: unexpected SHA256 {actual}")

def stage_files(names, folder='module'):
    stage = ROOT / '.build' / folder
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)
    for name in names:
        dest = stage / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / name, dest)
    for script in sorted(stage.rglob('*.sh')):
        subprocess.run(['sh', '-n', str(script)], check=True)
    return stage

def write_manifest(stage):
    # Magisk removes these root files after installation. Hash persistent payloads.
    manifest = ''.join(sha(p.read_bytes())+'  '+p.relative_to(stage).as_posix()+'\n'
                       for p in sorted(stage.rglob('*')) if p.is_file() and p.relative_to(stage).as_posix() not in ('customize.sh', 'README.md', 'config.sh'))
    (stage/'payload.sha256').write_text(manifest)

def build_native_pcm(version):
    """The Zygisk companion: a module of its own, so Magisk with Zygisk off skips only it."""
    properties = dict(line.split('=', 1) for line in (ROOT/'native-pcm/module.prop').read_text().splitlines() if '=' in line)
    if properties['version'].removesuffix('-experimental') != version:
        raise ValueError('native-pcm/module.prop: version differs from module.prop')
    for line in (ROOT/'src/pcm-float/build.sha256').read_text().splitlines():
        digest, rel = line.split()
        require_hash((ROOT/rel).read_bytes(), digest, rel)
    names = ['LICENSE', 'src/pcm-float/build.sha256', 'tools/build-pcm-float.sh']
    names += [p.relative_to(ROOT).as_posix() for p in sorted((ROOT/'src/pcm-float').glob('*.[ch]pp'))]
    stage = stage_files(names, 'native-pcm')
    for name in ('module.prop', 'customize.sh', 'post-fs-data.sh', 'config.sh'):
        shutil.copyfile(ROOT/'native-pcm'/name, stage/name)
        if name.endswith('.sh'):
            subprocess.run(['sh', '-n', str(stage/name)], check=True)
    (stage/'zygisk').mkdir()
    shutil.copyfile(ROOT/'bin/libfiretvav_pcmfloat.so', stage/'zygisk/armeabi-v7a.so')
    write_manifest(stage)
    archive(stage, f'firetv-av-native-pcm-v{version}.zip')

def archive(stage, name):
    dest = ROOT / 'dist' / name
    dest.parent.mkdir(exist_ok=True)
    with zipfile.ZipFile(dest, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for path in sorted(stage.rglob('*')):
            if not path.is_file():
                continue
            rel = path.relative_to(stage).as_posix()
            info = zipfile.ZipInfo(rel, (2026, 10, 6, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            mode = 0o755 if rel.endswith('.sh') or rel == 'bin/frida-inject' else 0o644
            info.external_attr = (0o100000 | mode) << 16
            z.writestr(info, path.read_bytes())
    digest = sha(dest.read_bytes())
    dest.with_suffix('.zip.sha256').write_text(f'{digest}  {dest.name}\n')
    print(dest)
    print('SHA256', digest)

import argparse
import json
import lzma
import urllib.request

VERSION = '17.22.2'
RUNTIME_SHA = '6a6d539f09cc2ed2679b8bdea3ce2cb343224adc6887d9fb227b5d1f41bebf07'
ARCHIVE_SHA = 'cb9621771f5922272ef64c51259b904027cb026d756864716fc98455f338d356'
URL = f'https://github.com/frida/frida/releases/download/{VERSION}/frida-inject-{VERSION}-android-arm.xz'

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime', type=Path, help='Existing official uncompressed ARM32 frida-inject')
    parser.add_argument('--fetch-runtime', action='store_true', help='Download the pinned official runtime')
    args = parser.parse_args()
    if args.runtime and args.fetch_runtime:
        parser.error('Choose --runtime or --fetch-runtime')
    path = args.runtime or ROOT / '.cache/frida-inject'
    if args.fetch_runtime:
        with urllib.request.urlopen(URL, timeout=60) as response:
            compressed = response.read()
        require_hash(compressed, ARCHIVE_SHA, 'Frida download')
        data = lzma.decompress(compressed)
        require_hash(data, RUNTIME_SHA, 'Frida runtime')
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(data)
    if not path.is_file():
        parser.error('Provide --runtime PATH or use --fetch-runtime once')
    runtime = path.read_bytes()
    require_hash(runtime, RUNTIME_SHA, 'Frida runtime')
    for line in (ROOT/'src/karat-audio-profiles.sha256').read_text().splitlines():
        digest, name = line.split()
        require_hash((ROOT/name).read_bytes(), digest, name)
    names = ['bin/karat-audio-profiles.dex', 'src/KaratAudioProfiles.java', 'src/karat-audio-profiles.sha256',
             'tools/build-karat-audio-profiles.py', 'src/karat-mode.js', 'src/karat-capabilities.js',
             'bin/gazelle-hdmi-profiles.dex', 'src/GazelleHdmiProfiles.java', 'tools/build-gazelle-hdmi-profiles.sh', 'module.prop', 'service.sh', 'post-fs-data.sh', 'customize.sh', 'action.sh', 'README.md', 'config.sh',
             'verify-firmware.sh', 'src/native.c',
             'src/agent.js', 'src/karat.js', 'src/gazelle-mode.js', 'src/gazelle-dsp.js', 'src/gazelle-truehd.js', 'src/gazelle-hires-ports.js', 'src/gazelle-usb-direct.js', 'src/usb-volume.c', 'LICENSE', 'NOTICE.md', 'CHANGELOG.md', 'build.py', 'build-video.sh']
    names += [p.relative_to(ROOT).as_posix() for directory in ('firmware', 'licenses', 'third_party', 'scripts', 'video', 'src/fel', 'src/mvc3d', 'src/chroma', 'src/hdr10', 'src/dvblack', 'src/dvlevels', 'src/vc1')
              for p in sorted((ROOT/directory).rglob('*')) if p.is_file() and 'node_modules' not in p.parts and '__pycache__' not in p.parts and not any(part.startswith('.') for part in p.relative_to(ROOT).parts) and not ('src' in p.relative_to(ROOT).parts and p.suffix == '.ko') and p.suffix not in ('.pyc', '.pyo', '.o', '.cmd', '.mod') and p.name not in ('Module.symvers', 'modules.order', 'dvfel.mod.c', 'ftav_chroma.mod.c', 'ftav_hdr10.mod.c', 'ftav_dvblack.mod.c', 'mvc3d.mod.c', 'gazelle_link.mod.c')]
    # Leftover HDR experiments must not enter the audio/FEL package.
    names = [name for name in names
             if not name.startswith(('src/video/', 'video/link/', 'video/sinks/', 'third_party/frida-java-bridge/'))
             and name not in ('uninstall.sh', 'video/classes.dex', 'video/guard-template.js', 'video/supervise.sh')]
    for required in ('video/fel/ps7702/dvfel.ko', 'video/fel/ps7713/dvfel.ko', 'video/fel/ps7714_5503/dvfel.ko', 'video/fel/ps7714_5506/dvfel.ko', 'video/fel/ps7714_5507/dvfel.ko', 'video/fel/ps7715/dvfel.ko', 'video/fel/ps7712/dvfel.ko', 'video/fel/ps7711/dvfel.ko', 'video/fel/ps7717/dvfel.ko', 'video/fel/ps7717_5746/dvfel.ko', 'video/fel/ps7718/dvfel.ko', 'video/mvc3d/ps7718/mvc3d.ko', 'video/hdr10/ps7718/ftav_hdr10.ko', 'video/dvblack/ps7718/ftav_dvblack.ko', 'video/dvlevels/ps7718/ftav_dvlevels.ko'):
        if not (ROOT/required).is_file():
            parser.error('Run build-video.sh first: missing '+required)
    subprocess.run(['python3', str(ROOT/'video-build-inputs.py'), 'check'], check=True)
    names += [p.relative_to(ROOT).as_posix() for p in sorted((ROOT/'src/iec-position').glob('*.[ch]'))]
    manifest = ROOT/'src/iec-position/build.sha256'
    for line in manifest.read_text().splitlines():
        digest, rel = line.split()
        require_hash((ROOT/rel).read_bytes(), digest, rel)
    names += ['src/iec-position/build.sha256', 'bin/libfiretvav_iecpos.so', 'src/gazelle-iec-position.js', 'tools/build-iec-position.sh']
    names += ['video-build-inputs.py', 'BUILDING.md', 'docs/FEL-INTERFACE.md', 'docs/DV-LEVELS-INTERFACE.md', 'docs/MVC3D-INTERFACE.md', 'docs/CHROMA-INTERFACE.md']
    names.append('src/overlay/build.sha256')
    for line in (ROOT/'src/overlay/build.sha256').read_text().splitlines():
        digest, rel = line.split()
        require_hash((ROOT/rel).read_bytes(), digest, rel)
        names.append(rel)
    settings_manifest = ROOT/'settings-app/build.sha256'
    for line in settings_manifest.read_text().splitlines():
        digest, rel = line.split()
        require_hash((ROOT/rel).read_bytes(), digest, rel)
        names.append(rel)
    names.append('settings-app/build.sha256')
    stage = stage_files(names)
    for pattern, count, script, output in (
        ('ps*.sha256', 4, 'agent.js', 'runtime.js'),
        ('karat-*.sha256', 2, 'karat.js', 'runtime-karat.js'),
    ):
        expected = [{line.split()[1]: line.split()[0] for line in p.read_text().splitlines()}
                    for p in sorted((ROOT/'firmware').glob(pattern))]
        if not expected or any(len(profile) != count for profile in expected):
            raise ValueError(f'Expected complete {count}-library profiles: {pattern}')
        source = 'try {\nconst EXPECTED_FIRMWARE_PROFILES=' + json.dumps(expected) + ';\n'
        source += 'const NATIVE_SOURCE=' + json.dumps((ROOT/'src/native.c').read_text()) + ';\n'
        if script == 'agent.js':
            source += (ROOT/'src/gazelle-iec-position.js').read_text() + '\n'
            source += (ROOT/'src/gazelle-mode.js').read_text() + '\n'
            source += (ROOT/'src/gazelle-dsp.js').read_text() + '\n'
            source += (ROOT/'src/gazelle-truehd.js').read_text() + '\n'
            source += (ROOT/'src/gazelle-hires-ports.js').read_text() + '\n'
            source += 'const USB_VOLUME_SOURCE=' + json.dumps((ROOT/'src/usb-volume.c').read_text()) + ';\n'
            source += (ROOT/'src/gazelle-usb-direct.js').read_text() + '\n'
        else:
            source += (ROOT/'src/karat-mode.js').read_text() + '\n'
            source += (ROOT/'src/karat-capabilities.js').read_text() + '\n'
        source += (ROOT/'src'/script).read_text()
        source += '\n} catch(e) {console.error("DTS_FATAL "+e.stack); throw e;}\n'
        (stage/output).write_text(source)
        subprocess.run(['node', '--check', str(stage/output)], check=True)
    (stage/'bin').mkdir(exist_ok=True)
    (stage/'bin/frida-inject').write_bytes(runtime)
    write_manifest(stage)
    properties = dict(line.split('=', 1) for line in (ROOT/'module.prop').read_text().splitlines() if '=' in line)
    version = properties['version'].removesuffix('-experimental')
    archive(stage, f'firetv-av-v{version}.zip')
    build_native_pcm(version)

if __name__ == '__main__':
    main()
