#!/usr/bin/env python3
"""scripts/vc1.sh on a made-up firmware: small files with a change list of the same form as tools/make-vc1-patch.py
writes. With --stock FOLDER (see that script) it also makes the list from real libraries and applies it."""
from pathlib import Path
import argparse
import hashlib
import os
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ElementTree

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--stock', type=Path)
parser.add_argument('--shell', default='sh', help='for example "busybox ash"')
args = parser.parse_args()
NAME = 'OMX.amlogic.wvc1.decoder.awesome'
LIBRARIES = ('system/lib/vndk-28/libstagefright_omx.so', 'system/lib/vndk-28/libstagefright_omx_utils.so',
             'system/lib/libstagefright_omx_utils.so', 'system/lib/libstagefright.so')
NEEDED = ('system/lib/libstagefright_foundation.so', 'system/lib/vndk-28/libstagefright_foundation.so',
          'vendor/lib/libomx_framework_alt.so', 'vendor/lib/libOmxVideo.so')
CODECS = '''<?xml version="1.0" encoding="utf-8" ?>
<MediaCodecs>
    <Include href="media_codecs_google_audio.xml" />
    <Decoders>
        <MediaCodec name="OMX.amlogic.mpeg2.decoder.awesome" type="video/mpeg2" >
            <Limit name="size" min="64x64" max="1920x1088" />
        </MediaCodec>
    </Decoders>
    <Encoders>
    </Encoders>
</MediaCodecs>
'''


def sha(data):
    return hashlib.sha256(data).hexdigest()


class Vc1(unittest.TestCase):
    stock = None

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='vc1-')
        self.root = Path(self.temp.name)
        self.module, self.bin = self.root/'module', self.root/'bin'
        for folder in ('system/lib/vndk-28', 'vendor/lib', 'vendor/etc', 'module/src/vc1', 'module/scripts', 'bin', 'mounts'):
            (self.root/folder).mkdir(parents=True)
        self.codecs = self.root/'vendor/etc/media_codecs.xml'
        self.codecs.write_text(CODECS)
        (self.root/'vendor/etc/media_codecs_ext.xml').write_text(f'<MediaCodec name="{NAME}" type="video/wvc1" >\n')
        if self.stock:
            for file in LIBRARIES + NEEDED:
                (self.root/file).write_bytes((self.stock/file).read_bytes())
            text = subprocess.run([sys.executable, str(ROOT/'tools/make-vc1-patch.py'), str(self.stock)],
                                  check=True, capture_output=True).stdout.decode()
        else:
            lines = []
            for file in NEEDED:
                (self.root/file).write_bytes(file.encode())
                lines.append(f'need /{file} {sha(file.encode())}')
            for i, file in enumerate(LIBRARIES):
                # The new bytes include zero, a line end, a backslash, a percent sign and a quote.
                old, new = bytes(range(1, 9)), b'\0\n\\%"\xff\x7f\0'
                data = bytes(i + n & 255 for n in range(600)).replace(old, bytes(8))
                data = data[:100] + old + data[108:]
                (self.root/file).write_bytes(data)
                lines += [f'file /{file} {sha(data)} {sha(data[:100] + new + data[108:])}',
                          f'edit 100 {old.hex()} {new.hex()}']
            text = '# made up\n' + '\n'.join(lines) + '\n'
        self.expected = {}
        for line in text.splitlines():
            if line.startswith('file '):
                _, file, _, changed = line.split()
                self.expected[file[1:]] = changed
        script = (ROOT/'modules/main/scripts/vc1.sh').read_text()
        self.assertEqual(script.count('=/vendor/etc/'), 2)
        script = script.replace('=/vendor/etc/', f'={self.root}/vendor/etc/')
        for place in ('/system/lib/', '/vendor/lib/'):
            text = text.replace(place, f'{self.root}{place}')
            self.assertEqual(script.count(place), script.count(f':{place}'))
            script = script.replace(place, f'{self.root}{place}')
        (self.module/'scripts/vc1.sh').write_text(script)
        self.patch = self.module/'src/vc1/test.patch'
        self.patch.write_text(text)
        # A list for another firmware comes first, and must not be used.
        (self.module/'src/vc1/another.patch').write_text(f'need {self.root}/vendor/lib/libOmxVideo.so {"0"*64}\n')
        # A bind mount is a copy here. What was there is kept, and comes back with umount. As in the kernel, nothing can
        # be mounted over a file that is itself a mount of a deleted one.
        name = '''name() { n=${1#"$ROOT"/}; echo "${n#system/lib/}"; }
file=$(name "$1" | tr / _)
'''
        self.program('mount', '''[ "$1 $2" = "-o bind" ] || exit 9
from=$3; shift 3
''' + name + '''[ ! -e "$ROOT/no-mount" ] || [ "$(name "$1")" != "$(cat "$ROOT/no-mount")" ] || exit 1
[ -e "$from.label" ] || exit 8
i=0; while [ -e "$ROOT/mounts/$file.$i" ]; do i=$((i+1)); done
[ $i = 0 ] || [ -e "$(cat "$ROOT/mounts/$file.from.$((i-1))")" ] || exit 1
cp "$1" "$ROOT/mounts/$file.$i"; echo "$from" > "$ROOT/mounts/$file.from.$i"; cat "$from" > "$1"
echo "mount $(name "$1") $(cat "$from.label")" >> "$ROOT/log"''')
        self.program('umount', name + '''i=0; while [ -e "$ROOT/mounts/$file.$((i+1))" ]; do i=$((i+1)); done
cat "$ROOT/mounts/$file.$i" > "$1"; rm "$ROOT/mounts/$file.$i"; echo "umount $(name "$1")" >> "$ROOT/log"''')
        self.program('chcon', 'echo "$1" > "$2.label"')
        self.program('log', 'echo "$*" >> "$ROOT/messages"')
        self.program('ls', '''[ "$1" = -Zd ] || exec /bin/ls "$@"
case "$2" in */lib/*) echo "u:object_r:system_file:s0 $2" ;; *) echo "u:object_r:vendor_configs_file:s0  $2" ;; esac''')
        (self.root/'build').write_text('PS7718.5826N\n')
        self.program('getprop', '''case "$1" in
    vendor.media.omx.display_mode.debug) cat "$ROOT/property" 2>/dev/null ;;
    ro.build.display.id) cat "$ROOT/build" ;;
    *) exit 9 ;;
esac''')
        self.program('resetprop', '''[ ! -e "$ROOT/no-property" ] || exit 1
case "$*" in
    "-n --delete vendor.media.omx.display_mode.debug") rm "$ROOT/property" ;;
    "-n vendor.media.omx.display_mode.debug "[012]) echo "$3" > "$ROOT/property" ;;
    *) exit 9 ;;
esac
echo "$*" >> "$ROOT/property-log"''')
        self.originals = self.contents()

    def tearDown(self):
        self.temp.cleanup()

    def program(self, name, body):
        (self.bin/name).write_text('#!/bin/sh\n' + body + '\n')
        (self.bin/name).chmod(0o755)

    def contents(self):
        return {f: (self.root/f).read_bytes() for f in LIBRARIES + NEEDED + ('vendor/etc/media_codecs.xml',)}

    def run_script(self, command):
        return subprocess.run([*args.shell.split(), str(self.module/'scripts/vc1.sh'), str(self.module), command],
                              env={**os.environ, 'PATH': f'{self.bin}:{os.environ["PATH"]}', 'ROOT': str(self.root)},
                              capture_output=True, text=True, timeout=30)

    def status(self):
        result = self.run_script('status')
        self.assertEqual((result.returncode, result.stderr), (0, ''))
        return result.stdout.strip()

    def refused(self, message, before=None):
        # before: the property's value ahead of the start, which has to be there again.
        if before is not None:
            (self.root/'property').write_text(before + '\n')
        result = self.run_script('start')
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(result.stderr, '')
        self.assertEqual(self.contents(), self.originals)
        self.assertIn(message, (self.root/'messages').read_text())
        self.assertIn(message, (self.module/'vc1/failed').read_text())
        self.assertFalse((self.module/'vc1/files').exists())
        if before is None:
            self.assertFalse((self.root/'property').exists())
        else:
            self.assertEqual((self.root/'property').read_text(), before + '\n')
            (self.root/'property').unlink()

    def test_start(self):
        self.assertEqual(self.status(), '0')
        result = self.run_script('start')
        self.assertEqual((result.returncode, result.stderr), (0, ''))
        now = self.contents()
        for file in LIBRARIES:
            self.assertEqual(sha(now[file]), self.expected[file])
        for file in NEEDED:
            self.assertEqual(now[file], self.originals[file])
        self.assertEqual((self.root/'log').read_text().splitlines(), [
            'mount vndk-28/libstagefright_omx.so u:object_r:system_file:s0',
            'mount vndk-28/libstagefright_omx_utils.so u:object_r:system_file:s0',
            'mount libstagefright_omx_utils.so u:object_r:system_file:s0',
            'mount libstagefright.so u:object_r:system_file:s0',
            'mount vendor/etc/media_codecs.xml u:object_r:vendor_configs_file:s0'])
        self.assertTrue((self.module/'vc1/starting').exists())
        self.assertEqual((self.root/'property').read_text(), '1\n')
        self.assertEqual(self.status(), '1')
        # Without the property the decoder is listed but crashes.
        (self.root/'property').unlink()
        self.assertEqual(self.status(), 'failed')
        # Once more in the codec list, first among the decoders, and nothing else changed there.
        codecs = ElementTree.fromstring(now['vendor/etc/media_codecs.xml'])
        decoders = codecs.find('Decoders')
        self.assertEqual([c.get('type') for c in codecs.iter('MediaCodec') if c.get('name') == NAME], ['video/wvc1'])
        self.assertEqual(decoders[0].get('name'), NAME)
        self.assertFalse(decoders[0].findall('Feature'))
        kept = now['vendor/etc/media_codecs.xml'].decode().splitlines()
        first = next(i for i, line in enumerate(kept) if NAME in line)
        del kept[first:first + 8]
        self.assertEqual(kept, CODECS.splitlines())

    def test_with_ac4_hidden(self):
        # hide-ac4.sh runs first and has already put its own list over the original.
        ac4 = '        <MediaCodec name="OMX.amlogic.audio.decoder.ac4" type="audio/ac4" />\n'
        self.codecs.write_text(CODECS.replace('    </Decoders>', ac4 + '    </Decoders>'))
        script = (ROOT/'modules/main/scripts/hide-ac4.sh').read_text()
        for old, new in (('=/vendor/etc/', f'={self.root}/vendor/etc/'), ('mktemp /dev/', f'mktemp {self.root}/')):
            self.assertEqual(script.count(old), 1)
            script = script.replace(old, new)
        (self.module/'scripts/hide-ac4.sh').write_text(script)
        subprocess.run([*args.shell.split(), str(self.module/'scripts/hide-ac4.sh')], check=True, timeout=30,
                       env={**os.environ, 'PATH': f'{self.bin}:{os.environ["PATH"]}', 'ROOT': str(self.root)})
        self.originals = self.contents()
        self.assertEqual(self.codecs.read_text(), CODECS)
        # A failure takes back only this script's part.
        (self.root/'no-mount').write_text('vendor/etc/media_codecs.xml')
        self.refused('replacing the codec list')
        (self.root/'no-mount').unlink()
        (self.module/'vc1/failed').unlink()
        result = self.run_script('start')
        self.assertEqual((result.returncode, result.stderr), (0, ''))
        self.assertEqual(self.status(), '1')
        self.assertIn(NAME, self.codecs.read_text())
        self.assertNotIn('ac4', self.codecs.read_text())

    def test_unfinished_start(self):
        # The last start with the changes did not finish: stay off until the user chooses again.
        (self.module/'vc1').mkdir()
        (self.module/'vc1/starting').touch()
        self.refused('did not finish')
        self.assertFalse((self.module/'vc1/starting').exists())
        self.assertEqual(self.status(), 'failed')
        self.assertNotEqual(self.run_script('start').returncode, 0)
        self.assertEqual(self.contents(), self.originals)
        (self.module/'vc1/failed').unlink()
        self.assertEqual(self.run_script('start').returncode, 0)
        self.assertEqual(self.status(), '1')

    def test_other_firmware(self):
        for file in LIBRARIES + NEEDED:
            with self.subTest(file):
                data = (self.root/file).read_bytes()
                (self.root/file).write_bytes(data + b'x')
                self.originals = self.contents()
                self.assertEqual(self.status(), 'unavailable')
                self.refused('no changes for this Fire OS version')
                (self.module/'vc1/failed').unlink()
                (self.root/file).write_bytes(data)
        self.originals = self.contents()
        (self.root/'vendor/etc/media_codecs_ext.xml').write_text('<Included/>\n')
        self.assertEqual(self.status(), 'unavailable')
        self.refused('no VC-1 decoder')

    def test_other_builds(self):
        # PS7717.5741 has the same eight libraries. Only builds this was tested on count.
        for build in ('PS7717.5741N', 'PS7719.5896N', 'PS7718.5826', 'PS7718.5826NN', 'PS7718', ''):
            with self.subTest(build):
                (self.root/'build').write_text(build + '\n')
                self.assertEqual(self.status(), 'unavailable')
                self.refused('not tested on this Fire OS build')
                self.assertEqual(self.status(), 'unavailable')
                self.assertFalse((self.root/'log').exists())
                (self.module/'vc1/failed').unlink()

    def test_incomplete_list(self):
        whole = self.patch.read_text().splitlines()
        named = [i for i, line in enumerate(whole) if line.startswith(('need ', 'file '))]
        self.assertEqual(len(named), len(NEEDED) + len(LIBRARIES))
        third = named[len(NEEDED) + 2]
        lists = {'empty': [], 'comments only': whole[:1], 'first two libraries': whole[:third],
                 'one library twice': whole[:third] + whole[named[len(NEEDED) + 1]:third] + whole[named[-1]:],
                 'all twice': whole + whole, 'another library too': whole + [f'need {self.codecs} {sha(CODECS.encode())}']}
        for i in named:
            end = next((n for n in named if n > i), len(whole))
            lists[f'without {whole[i].split()[1]}'] = whole[:i] + whole[end:]
        for name, lines in lists.items():
            with self.subTest(name):
                self.patch.write_text(''.join(line + '\n' for line in lines))
                self.assertEqual(self.status(), 'unavailable')
                self.refused('no changes for this Fire OS version', before='0')
                self.assertFalse((self.root/'log').exists())
                (self.module/'vc1/failed').unlink()
        # Cut off anywhere in the text, the list never leads to a start with some of the changes.
        text = '\n'.join(whole) + '\n'
        for size in range(0, len(text) - 1, max(1, len(text)//60)):
            with self.subTest(size=size):
                self.patch.write_text(text[:size])
                self.assertNotEqual(self.run_script('start').returncode, 0)
                self.assertEqual(self.contents(), self.originals)
                self.assertFalse((self.root/'log').exists() or (self.root/'property').exists())
                (self.module/'vc1/failed').unlink()

    def test_property_is_put_back(self):
        # Refused before the property is changed: it is not touched at all.
        library = self.root/LIBRARIES[0]
        data = library.read_bytes()
        library.write_bytes(data + b'x')
        self.originals = self.contents()
        self.refused('no changes for this Fire OS version', before='0')
        library.write_bytes(data)
        self.originals = self.contents()
        (self.module/'vc1/failed').unlink()
        (self.module/'vc1/starting').touch()
        self.refused('did not finish', before='1')
        (self.module/'vc1/failed').unlink()
        self.assertFalse((self.root/'property-log').exists())
        # Refused after that: its value comes back, or it is removed if it had none.
        (self.root/'no-mount').write_text('vendor/etc/media_codecs.xml')
        for before in ('0', '1', '2', None):
            with self.subTest(before):
                self.refused('replacing the codec list', before)
                (self.module/'vc1/failed').unlink()
        self.assertEqual((self.root/'property-log').read_text().splitlines(), [
            f'-n {change}' for before in ('0', '1', '2') for change in
            ('vendor.media.omx.display_mode.debug 1', f'vendor.media.omx.display_mode.debug {before}')] + [
            '-n vendor.media.omx.display_mode.debug 1', '-n --delete vendor.media.omx.display_mode.debug'])
        (self.root/'no-mount').unlink()
        (self.root/'no-property').touch()
        self.refused('choosing the picture path', before='0')
        (self.root/'no-property').unlink()
        (self.module/'vc1/failed').unlink()
        (self.root/'property').write_text('0\n')
        self.assertEqual(self.run_script('start').returncode, 0)
        self.assertEqual((self.root/'property').read_text(), '1\n')
        self.assertEqual(self.status(), '1')

    def test_failures_leave_nothing_behind(self):
        for name in [file.replace('system/lib/', '') for file in LIBRARIES] + ['vendor/etc/media_codecs.xml']:
            with self.subTest(name):
                (self.root/'no-mount').write_text(name)
                self.refused('replacing')
                self.assertEqual(self.status(), 'failed')
                (self.module/'vc1/failed').unlink()
                self.assertFalse((self.module/'vc1/starting').exists())
        (self.root/'no-mount').unlink()
        (self.root/'no-property').touch()
        self.refused('choosing the picture path')
        (self.root/'no-property').unlink()
        (self.module/'vc1/failed').unlink()
        for text in (CODECS.replace('Decoders>', 'Other>'),
                     CODECS.replace('mpeg2.decoder', 'wvc1.decoder')):
            self.codecs.write_text(text)
            self.originals = self.contents()
            self.refused('unfamiliar codec list')
            (self.module/'vc1/failed').unlink()
        self.codecs.write_text(CODECS)
        self.originals = self.contents()
        # A change that does not give the tested result.
        self.patch.write_text(self.patch.read_text().replace('edit ', 'edit 1', 1))
        self.refused('is not as expected')


if args.stock:
    class Vc1Real(Vc1):
        stock = args.stock

        def test_shipped_list(self):
            # The list in the module is byte for byte what the tool makes from these libraries.
            made = subprocess.run([sys.executable, str(ROOT/'tools/make-vc1-patch.py'), str(self.stock)],
                                  check=True, capture_output=True).stdout
            self.assertIn(made, [file.read_bytes() for file in (ROOT/'src/vc1').glob('*.patch')])

        def test_other_libraries_are_refused(self):
            # The generator stops when any part it relies on is different: the entries it changes, the exported name,
            # the vendor's type number and the decoder itself.
            role = [b'image_decoder.heic', b'MEDIA_MIMETYPE_IMAGE_ANDROID_HEICE']
            kind = [b'video/wvc1', b'MEDIA_MIMETYPE_VIDEO_WMV_VC1E']
            texts = {**{file: role for file in LIBRARIES[:3]}, **{file: kind for file in NEEDED[:2]},
                     LIBRARIES[3]: [b'MEDIA_MIMETYPE_IMAGE_ANDROID_HEICE', b'APS2', bytes.fromhex('0d22794409680968')],
                     NEEDED[2]: [b'.wvc1\0', bytes.fromhex('0126c7f60076')],
                     NEEDED[3]: [b'OMX.amlogic.wvc1.decoder.awesome']}
            for name, changes in texts.items():
                for change in changes:
                    with self.subTest(name, change=change):
                        folder = Path(tempfile.mkdtemp(dir=self.root))
                        for file in texts:
                            data = (self.stock/file).read_bytes()
                            if file == name:
                                self.assertIn(change, data)
                                data = data.replace(change, bytes([change[0] ^ 1]) + change[1:])
                            (folder/file).parent.mkdir(parents=True, exist_ok=True)
                            (folder/file).write_bytes(data)
                        result = subprocess.run([sys.executable, str(ROOT/'tools/make-vc1-patch.py'), str(folder)],
                                                capture_output=True, text=True)
                        self.assertNotEqual(result.returncode, 0)
                        self.assertEqual(result.stdout, '')
                        self.assertIn('make-vc1-patch: ', result.stderr)

unittest.main(argv=[__file__], verbosity=2)
