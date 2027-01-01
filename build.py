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

def package_name(name, module):
    # Magisk expects each module's entry points at the root of its own ZIP.
    # Retain the historical locations of bundled build notes and video tools.
    if Path(name).is_absolute() or '..' in Path(name).parts:
        raise ValueError(f'Invalid package path: {name}')
    if name.startswith('modules/') and not name.startswith(f'modules/{module}/'):
        raise ValueError(f'Unexpected input for {module}: {name}')
    if name in ('docs/BUILDING.md', 'tools/build-video.sh', 'tools/video-build-inputs.py'):
        return Path(name).name
    return name.removeprefix(f'modules/{module}/')

def stage_files(names, module='main'):
    folder = 'module' if module == 'main' else module
    stage = ROOT / '.build' / folder
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)
    for name in names:
        dest = stage / package_name(name, module)
        if dest.exists():
            raise ValueError(f'Duplicate ZIP entry: {dest}')
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / name, dest)
    for script in sorted(stage.rglob('*.sh')):
        subprocess.run(['sh', '-n', str(script)], check=True)
    return stage

def write_manifest(stage):
    # Magisk removes installer files, and users can edit config.sh after installation.
    excluded = ('customize.sh', 'README.md', 'config.sh', 'payload.sha256')
    manifest = ''.join(sha(p.read_bytes())+'  '+p.relative_to(stage).as_posix()+'\n'
                       for p in sorted(stage.rglob('*')) if p.is_file() and p.relative_to(stage).as_posix() not in excluded)
    (stage/'payload.sha256').write_text(manifest)

    # Pin the complete manifest and pristine defaults in the installer for both ZIPs.
    installer = stage/'customize.sh'
    script = installer.read_text()
    for token, name in (('@PAYLOAD_SHA256@', 'payload.sha256'), ('@CONFIG_SHA256@', 'config.sh')):
        if script.count(token) != 1:
            raise ValueError(f'{installer}: expected exactly one {token}')
        script = script.replace(token, sha((stage/name).read_bytes()))
    installer.write_text(script)
    subprocess.run(['sh', '-n', str(installer)], check=True)

def stage_module(names, manifests, module='main'):
    """Verify build inputs by repository path, then store ZIP paths in the bundled checksums."""
    checksums = {}
    inputs = set(names)
    for manifest in manifests:
        entries = []
        for line in (ROOT / manifest).read_text().splitlines():
            digest, name = line.split()
            dest = package_name(name, module)
            require_hash((ROOT / name).read_bytes(), digest, name)
            entries.append(f'{digest}  {dest}\n')
            inputs.add(name)
        checksums[manifest] = ''.join(entries)
    stage = stage_files(sorted(inputs), module)
    for manifest, text in checksums.items():
        path = stage / manifest
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
    return stage

def module_version(module):
    prop = ROOT / 'modules' / module / 'module.prop'
    properties = dict(line.split('=', 1) for line in prop.read_text().splitlines() if '=' in line)
    return properties['version'].removesuffix('-experimental')

def build_native_pcm(version):
    """Keep Zygisk optional by packaging the companion separately."""
    if module_version('native-pcm') != version:
        raise ValueError('Companion version differs from the main module')
    names = ['LICENSE', 'tools/build-pcm-float.sh']
    names += [p.relative_to(ROOT).as_posix() for p in sorted((ROOT/'src/pcm-float').glob('*.[ch]pp'))]
    names += ['modules/native-pcm/' + name for name in
              ('module.prop', 'customize.sh', 'post-fs-data.sh', 'config.sh', 'zygisk/armeabi-v7a.so')]
    stage = stage_module(names, ['src/pcm-float/build.sha256'], 'native-pcm')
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
    names = ['src/KaratAudioProfiles.java', 'tools/build-iec-position.sh',
             'tools/build-karat-audio-profiles.py', 'src/karat-mode.js', 'src/karat-capabilities.js',
             'modules/main/bin/gazelle-hdmi-profiles.dex', 'src/GazelleHdmiProfiles.java',
             'tools/build-gazelle-hdmi-profiles.sh', 'README.md', 'src/native.c',
             'src/agent.js', 'src/karat.js', 'src/gazelle-mode.js', 'src/gazelle-dsp.js',
             'src/gazelle-truehd.js', 'src/gazelle-hires-ports.js', 'src/gazelle-usb-direct.js',
             'src/usb-volume.c', 'src/gazelle-iec-position.js', 'LICENSE', 'NOTICE.md',
             'CHANGELOG.md', 'build.py', 'tools/build-video.sh', 'tools/video-build-inputs.py']
    names += ['modules/main/' + name for name in
              ('module.prop', 'service.sh', 'post-fs-data.sh', 'customize.sh', 'action.sh', 'config.sh',
               'verify-firmware.sh', 'bin/karat-audio-profiles.dex', 'bin/libfiretvav_iecpos.so',
               'bin/ssm-audio.js', 'bin/FireTVAV.apk')]
    names += [p.relative_to(ROOT).as_posix() for directory in
              ('modules/main/firmware', 'licenses', 'third_party', 'modules/main/scripts',
               'modules/main/video', 'src/fel', 'src/mvc3d', 'src/chroma', 'src/hchroma', 'src/dvdcolor', 'src/hdr10',
               'src/av1', 'src/dvblack', 'src/dvlevels', 'src/vc1')
              for p in sorted((ROOT / directory).rglob('*'))
              if p.is_file() and not any(part.startswith('.') or part in ('node_modules', '__pycache__')
                                         for part in p.relative_to(ROOT).parts)
              and not (directory.startswith('src/') and p.suffix == '.ko')
              and p.suffix not in ('.pyc', '.pyo', '.o', '.cmd', '.mod')
              and not p.name.endswith('.mod.c') and p.name not in ('Module.symvers', 'modules.order')]
    # Leftover HDR experiments must not enter the audio/FEL package.
    names = [name for name in names
             if not name.startswith(('modules/main/video/link/', 'modules/main/video/sinks/',
                                     'third_party/frida-java-bridge/'))
             and name not in ('modules/main/uninstall.sh', 'modules/main/video/classes.dex',
                              'modules/main/video/guard-template.js', 'modules/main/video/supervise.sh')]
    subprocess.run(['python3', str(ROOT / 'tools/video-build-inputs.py'), 'check'], check=True)
    names += [p.relative_to(ROOT).as_posix() for p in sorted((ROOT / 'docs').rglob('*.md')) if p.is_file()]
    names += [p.relative_to(ROOT).as_posix() for p in sorted((ROOT/'src/iec-position').glob('*.[ch]'))]
    manifests = ['src/karat-audio-profiles.sha256', 'src/iec-position/build.sha256',
                 'src/overlay/build.sha256', 'settings-app/build.sha256']
    stage = stage_module(names, manifests)
    for pattern, count, script, output in (
        ('ps*.sha256', 4, 'agent.js', 'runtime.js'),
        ('karat-*.sha256', 2, 'karat.js', 'runtime-karat.js'),
    ):
        expected = [{line.split()[1]: line.split()[0] for line in p.read_text().splitlines()}
                    for p in sorted((ROOT/'modules/main/firmware').glob(pattern))]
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
    version = module_version('main')
    archive(stage, f'firetv-av-v{version}.zip')
    build_native_pcm(version)

if __name__ == '__main__':
    main()
