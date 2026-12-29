#!/usr/bin/env python3
"""Works out the byte changes that make Fire OS's media libraries accept VC-1 (video/wvc1).

    make-vc1-patch.py STOCK_FOLDER > src/vc1/ps7718.patch

STOCK_FOLDER holds these libraries of one Fire OS version, by their paths on the Cube:
  /system/lib:          libstagefright.so libstagefright_omx_utils.so libstagefright_foundation.so
  /system/lib/vndk-28:  libstagefright_omx.so libstagefright_omx_utils.so libstagefright_foundation.so
  /vendor/lib:          libomx_framework_alt.so libOmxVideo.so
Nothing of them ends up in the result but the few bytes that change.

Android 9 lists a decoder only if two tables in its own code know the video type, and VC-1 is in neither. Both have
an entry for HEIC still images, which no decoder on the Cube serves (Android decodes HEIC with the HEVC decoder).
That entry becomes VC-1:
  GetComponentRole: type and role. The imported name MEDIA_MIMETYPE_IMAGE_ANDROID_HEIC becomes
    MEDIA_MIMETYPE_VIDEO_WMV_VC1, "image_decoder.heic" becomes "video_decoder.wvc1" (the same length). Players and
    mediaserver have the function from /system/lib/libstagefright_omx_utils.so. The decoder service (media.codec) loads
    the vndk-28 folder, where two libraries have it and the load order decides, so both change. Nothing loads the
    fourth copy, /system/lib/libstagefright_omx.so.
  libstagefright.so, the table behind GetVideoCodingTypeFromMime: only that entry's own instructions change, as the
    imported name has other users here. The text video/wvc1 goes over the build ID, which only crash reports read.
Every assumption is checked, and any surprise stops the script.
"""
from pathlib import Path
import hashlib
import struct
import sys

HEIC = b'_ZN7android33MEDIA_MIMETYPE_IMAGE_ANDROID_HEICE'
VC1 = b'_ZN7android28MEDIA_MIMETYPE_VIDEO_WMV_VC1E'
MIME = b'video/wvc1\0'


def need(condition, message):
    if not condition:
        raise SystemExit('make-vc1-patch: ' + message)


class Library:
    def __init__(self, path):
        self.path, self.data = path, path.read_bytes()
        d = self.data
        need(d[:6] == b'\x7fELF\x01\x01' and d[18:20] == b'\x28\x00', f'{path.name} is not a 32-bit ARM library')
        phoff, count = struct.unpack_from('<I', d, 28)[0], struct.unpack_from('<H', d, 44)[0]
        headers = [struct.unpack_from('<8I', d, phoff + 32*i) for i in range(count)]
        self.segments = [(h[2], h[1], h[4], h[6]) for h in headers if h[0] == 1]  # address, offset, size, flags
        self.notes = [(h[1], h[4]) for h in headers if h[0] == 4]
        dynamic = next(h for h in headers if h[0] == 2)
        tags = dict(struct.unpack_from('<2I', d, dynamic[1] + i) for i in range(dynamic[4] - 8, -8, -8))
        self.strtab, self.strsize, self.symtab = self.offset(tags[5]), tags[10], self.offset(tags[6])
        need(self.symtab < self.strtab, f'{path.name}: unexpected symbol table')
        self.symbols = [struct.unpack_from('<IIIBBH', d, self.symtab + i)
                        for i in range(0, self.strtab - self.symtab - 15, 16)]

    def offset(self, address):
        for start, offset, size, _ in self.segments:
            if start <= address < start + size:
                return address - start + offset
        return None

    def text(self, offset):
        return self.data[offset:self.data.index(b'\0', offset)]

    def symbol(self, name):
        found = [s for s in self.symbols if self.text(self.strtab + s[0]) == name]
        need(len(found) == 1, f'{self.path.name}: {name.decode()} appears {len(found)} times')
        return found[0]

    def one(self, content, what):
        first = self.data.find(content)
        need(first >= 0 and self.data.find(content, first + 1) < 0, f'{self.path.name}: {what} is not there once')
        return first


def component_role(lib, foundation):
    # The other library has to export the new name, with the text the vendor's codec file uses.
    exported = foundation.symbol(VC1)
    need(exported[5] != 0, 'video/wvc1 is not exported')
    pointer = struct.unpack_from('<I', foundation.data, foundation.offset(exported[1]))[0]
    need(foundation.text(foundation.offset(pointer)) + b'\0' == MIME, 'the exported VC-1 type is not video/wvc1')
    entry = lib.symbol(HEIC)
    need(entry[5] == 0, 'the HEIC type is not imported')
    need(all(lib.text(lib.strtab + s[0]) != VC1 for s in lib.symbols), 'VC-1 is already in use')
    start = lib.strtab + entry[0]
    # No other name may live inside this one.
    need(not any(entry[0] < s[0] <= entry[0] + len(HEIC) for s in lib.symbols), 'the HEIC name is shared')
    role = lib.one(b'\0image_decoder.heic\0', 'the HEIC role') + 1
    return [(start, HEIC, VC1.ljust(len(HEIC), b'\0')), (role, b'image_decoder.heic', b'video_decoder.wvc1')]


def coding_type(vendor):
    """The number the vendor's decoder uses for the role video_decoder.wvc1: OmxVideoDecoder::setInputCoding."""
    d = vendor.data
    start = vendor.symbol(b'_ZN7android15OmxVideoDecoder14setInputCodingEPKc')
    address, end = start[1] & ~1, (start[1] & ~1) + start[2]
    wvc1 = vendor.offset(address)
    literals, base, found = {}, None, []
    while address < end:
        h, h2 = struct.unpack_from('<2H', d, vendor.offset(address))
        if h >> 11 == 9:
            literals[h >> 8 & 7] = struct.unpack_from('<I', d, vendor.offset((address + 4 & ~3) + (h & 255)*4))[0]
        elif h & 0xfff8 == 0x4478 and h & 7 in literals:
            where = vendor.offset(literals.pop(h & 7) + address + 4 & 0xffffffff)
            if where and d[where:where + 6] == b'.wvc1\0':
                found.append(address)
        elif h == 0x2601 and h2 == 0xf6c7 and struct.unpack_from('<H', d, vendor.offset(address + 4))[0] == 0x7600:
            base = 0x7f000001  # movs r6, #1 ; movt r6, #0x7f00
        address += 4 if h >> 11 in (0x1d, 0x1e, 0x1f) else 2
    need(wvc1 and base and len(found) == 1, 'the vendor decoder has no VC-1 role as expected')
    # add r1, pc ; bl strstr ; cmp r0, #0 ; mov r7, r6 ; bne.w <store r7 as the type>
    code = struct.unpack_from('<6H', d, vendor.offset(found[0]))
    need(code[3:5] == (0x2800, 0x4637) and code[5] & 0xfbc0 == 0xf040, 'the vendor decoder sets another VC-1 type')
    return base


def references(lib, target):
    """Every place in the code that computes this address: ldr rN, [pc, #x] ... add rN, pc."""
    d, found = lib.data, []
    for start, offset, size, flags in lib.segments:
        if not flags & 1:
            continue
        loaded, address = {}, start
        while address < start + size - 4:
            h, h2 = struct.unpack_from('<2H', d, address - start + offset)
            literal = register = None
            if h >> 11 == 9:
                register, literal = h >> 8 & 7, (address + 4 & ~3) + (h & 255)*4
            elif h == 0xf8df:
                register, literal = h2 >> 12, (address + 4 & ~3) + (h2 & 0xfff)
            if literal is not None and lib.offset(literal) is not None and lib.offset(literal) + 4 <= len(d):
                loaded[register] = literal, struct.unpack_from('<I', d, lib.offset(literal))[0]
            if h & 0xff78 == 0x4478:
                register = h & 7 | h >> 4 & 8
                if register in loaded and loaded[register][1] + address + 4 & 0xffffffff == target:
                    found.append((address, register, loaded[register][0]))
            address += 4 if h >> 11 in (0x1d, 0x1e, 0x1f) else 2
    return found


def heic_slot(lib):
    """The address of the table entry the loader fills in for the imported HEIC name, from the packed relocations."""
    d, wanted = lib.data, lib.symbols.index(lib.symbol(HEIC))
    position = lib.one(b'APS2', 'the packed relocation table') + 4

    def number():
        nonlocal position
        value = shift = 0
        while True:
            byte = d[position]
            position += 1
            value |= (byte & 127) << shift
            shift += 7
            if not byte & 128:
                return value - (1 << shift) if byte & 64 else value

    count, address, info, slots = number(), number(), 0, []
    while count > 0:
        size, flags = number(), number()
        need(0 < size <= count and not flags & 8, 'unexpected relocations')
        delta = number() if flags & 2 else None
        if flags & 1:
            info = number()
        for _ in range(size):
            address += delta if flags & 2 else number()
            if not flags & 1:
                info = number()
            if info >> 8 == wanted:
                slots.append((address, info & 255))
        count -= size
    need(len(slots) == 1 and slots[0][1] == 21, 'the HEIC type is not imported once')  # R_ARM_GLOB_DAT
    return slots[0][0]


def coding_table(lib, number):
    need(number >> 16 == 0x7f00 and number & 0xffff < 256, 'the type number does not fit')
    d = lib.data
    build_id = [(offset + 16, d[offset + 4]) for start, size in lib.notes
                for offset in range(start, start + size - 16, 4)
                if d[offset:offset + 4] == b'\4\0\0\0' and d[offset + 8:offset + 16] == b'\3\0\0\0GNU\0']
    need(len(build_id) == 1 and build_id[0][1] >= len(MIME), 'no room for the VC-1 type')
    build_id = build_id[0][0]
    segment = next(s for s in lib.segments if s[1] <= build_id < s[1] + s[2])
    text = build_id - segment[1] + segment[0]
    changes = []
    # The table entry: ldr r1, [pc, #x] ; movs r2, #13 ; add r1, pc ; ldr r1, [r1] ; ldr r1, [r1]
    for address, register, literal in references(lib, heic_slot(lib)):
        offset = lib.offset(address)
        code = struct.unpack_from('<5H', d, offset - 4)
        if code[0] >> 8 == 0x49 and code[1:] == (0x220d, 0x4479, 0x6809, 0x6809) and register == 1:
            # ... movs r2, #1 ; add r1, pc ; movt r2, #0x7f00
            changes += [(offset - 2, d[offset - 2:offset + 6],
                         struct.pack('<4H', 0x2200 | number & 255, 0x4479, 0xf6c7, 0x7200)),
                        (lib.offset(literal), d[lib.offset(literal):lib.offset(literal) + 4],
                         struct.pack('<I', text - address - 4 & 0xffffffff))]
            # Nothing else may load that number.
            need(sum(r[2] == literal for r in references(lib, heic_slot(lib))) == 1, 'the entry is shared')
    need(len(changes) == 2, 'the HEIC entry of the type table does not look as expected')
    return [(build_id, d[build_id:build_id + len(MIME)], MIME)] + changes


def main(folder):
    names = ('system/lib/libstagefright_foundation.so', 'system/lib/vndk-28/libstagefright_foundation.so',
             'vendor/lib/libomx_framework_alt.so', 'vendor/lib/libOmxVideo.so', 'system/lib/libstagefright.so',
             'system/lib/libstagefright_omx_utils.so', 'system/lib/vndk-28/libstagefright_omx.so',
             'system/lib/vndk-28/libstagefright_omx_utils.so')
    foundation, vndk_foundation, vendor, decoder, media, utils, vndk_omx, vndk_utils = libraries = [
        Library(folder/name) for name in names]
    places = {id(lib): '/' + name for lib, name in zip(libraries, names)}
    number = coding_type(vendor)
    decoder.one(b'\0OMX.amlogic.wvc1.decoder.awesome\0', 'the VC-1 decoder')
    decoder.symbol(b'_ZN7android7amlpeer22AmlogicVideoDecoderVc113prepareEsDataEPjP20OMX_BUFFERHEADERTYPE')
    lines = ['# Made by tools/make-vc1-patch.py. file: stock SHA-256, patched SHA-256. need: a file it was made with.',
             '# edit: offset, old bytes, new bytes.']
    for lib in (foundation, vndk_foundation, vendor, decoder):
        lines.append(f'need {places[id(lib)]} {hashlib.sha256(lib.data).hexdigest()}')
    for lib, changes in ((vndk_omx, component_role(vndk_omx, vndk_foundation)),
                         (vndk_utils, component_role(vndk_utils, vndk_foundation)),
                         (utils, component_role(utils, foundation)), (media, coding_table(media, number))):
        result = bytearray(lib.data)
        for offset, old, new in changes:
            need(result[offset:offset + len(old)] == old and len(old) == len(new), 'internal error')
            result[offset:offset + len(new)] = new
        lines.append(f'file {places[id(lib)]} {hashlib.sha256(lib.data).hexdigest()} '
                     f'{hashlib.sha256(result).hexdigest()}')
        lines += [f'edit {offset} {old.hex()} {new.hex()}' for offset, old, new in changes]
    # Unix line ends on every system: the Cube's shell would take a carriage return as part of a checksum.
    sys.stdout.buffer.write(('\n'.join(lines) + '\n').encode())


if __name__ == '__main__':
    need(len(sys.argv) == 2, 'give the folder with the stock libraries')
    main(Path(sys.argv[1]))
