#!/usr/bin/env python3
"""Make a DTS-HD MA 2.0 track with a small core: our own beeps and silence, nothing from a disc.

ffmpeg encodes the core. The lossless part, the sound minus the decoded core, is written here. The format is in
ETSI TS 102 114. At the end ffmpeg decodes the result, and it has to match the sound exactly.

usage: make_sample.py OUT.dts SECONDS SILENCE_ENDS [TONE]
A 0.1 s beep each second after the silence. With TONE, a tone plays for that many seconds before it.
"""
import os, subprocess, sys, tempfile
import numpy as np

FF = os.environ.get('FFMPEG', 'ffmpeg')
N = 512


def crc16(data):
    c = 0xffff
    for x in data:
        c ^= x << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021 if c & 0x8000 else c << 1) & 0xffff
    return c.to_bytes(2, 'big')


class Bits:
    def __init__(self):
        self.s = []

    def put(self, value, count):
        assert 0 <= value < 1 << count
        self.s.append(format(value, f'0{count}b') if count else '')
        return self

    def bytes(self, size=0):
        s = ''.join(self.s)
        size = size or -(-len(s) // 8)
        assert len(s) <= size * 8
        return int(s.ljust(size * 8, '0') or '0', 2).to_bytes(size, 'big')


def segment(x):
    """One segment of both channels: a coding flag and a parameter for each, then the samples."""
    flags, parameters, codes = Bits().put(0, 1), Bits(), []
    for ch in x:
        u = np.where(ch >= 0, 2 * ch, -2 * ch - 1)
        best = min(range(24), key=lambda k: int((u >> k).sum()) + (1 + k) * len(u))
        if not u.any():                     # linear code with no bits: the whole channel is zero
            flags.put(0, 1); parameters.put(0, 5); continue
        flags.put(1, 1).put(0, 1); parameters.put(best, 5)
        codes += ['0' * (int(v) >> best) + '1' + (format(int(v) & ((1 << best) - 1), f'0{best}b') if best else '') for v in u]
    return flags, parameters, codes


def xll(r):
    """A lossless frame: r is 2 x 512, sound minus decoded core."""
    order = []
    for c in range(2):
        d = r[c]; cost = []
        for _ in range(4):
            cost.append(int(np.abs(d).sum())); d = np.diff(d, prepend=0)
        order.append(int(np.argmin(cost)))
    e = np.stack([np.diff(r[c], n=order[c], prepend=[0] * order[c]) if order[c] else r[c] for c in range(2)])
    data = []
    for s in range(2):
        flags, parameters, codes = segment(e[:, 256 * s:256 * s + 256])
        b = Bits().put(0, 1) if s else Bits()           # segment 1: its own parameters
        b.s += flags.s
        if s == 0:                                       # part A of segment 0 is empty
            for p in parameters.s: b.put(0, 5); b.s.append(p)
        else:
            b.s += parameters.s
        b.s += codes; data.append(b.bytes())
    bits = max(5, max(len(d) for d in data).bit_length())
    table = Bits()
    for d in data: table.put(len(d) - 1, bits)
    table = table.bytes(); table += crc16(table)
    channels = Bits().put(9, 10).put(1, 4).put(0, 2).put(23, 5).put(23, 5).put(12, 4).put(0, 4)
    channels.put(1, 1).put(0, 1).put(1, 1).put(1, 1).put(6, 3)    # primary, no downmix, in the hierarchy, left and right
    channels.put(0, 1).put(0, 8).put(order[0], 2).put(order[1], 2)
    channels = channels.bytes(8); channels += crc16(channels)
    body = channels + table + b''.join(data)
    for nbits in range(5, 17):                            # the size field is part of the size
        length = -(-(74 + nbits) // 8) + 2
        size = -(-(length + len(body)) // 4) * 4          # a multiple of 4 bytes
        if size <= 1 << nbits: break
    head = Bits().put(0x41A29547, 32).put(0, 4).put(length - 1, 8).put(nbits - 1, 5).put(size - 1, nbits).put(0, 4).put(1, 4).put(8, 4)
    head = head.put(bits - 1, 5).put(0, 2).put(0, 1).put(2, 5).bytes(length - 2); head += crc16(head[4:])
    return (head + body).ljust(size, b'\0')


def extension(r):
    frame = xll(r); size = len(frame)
    h = Bits().put(0x64582025, 32).put(0, 8).put(0, 2).put(0, 1).put(31, 8).put(32 + size - 1, 16)
    h.put(1, 1).put(2, 2).put(0, 3).put(0, 1).put(0, 3).put(0, 3).put(1, 1).put(1, 8).put(0, 1).put(size - 1, 16)
    d = Bits().put(13, 9).put(0, 3).put(0, 3).put(23, 5).put(12, 4).put(1, 8).put(1, 1).put(1, 1).put(0, 2).put(2, 4).put(0, 3)
    d.put(0, 1).put(0, 1).put(0, 2).put(0x201, 12).put(size - 1, 16).put(1, 1).put(8, 4).put(0, 5).put(0, 1).put(0, 16).put(0, 3)
    d.s.append('0' * (14 * 8 - sum(map(len, d.s))))
    h.s += d.s
    head = h.bytes(30); head += crc16(head[5:])
    return head + frame


def ffmpeg(*a, data=None):
    return subprocess.run([FF, '-v', 'error', '-nostdin' if data is None else '-hide_banner', *a], input=data, capture_output=True, check=True).stdout


def core(pcm):
    return ffmpeg('-f', 's32le', '-ar', '48000', '-ac', '2', '-i', '-', '-c:a', 'dca', '-strict', '-2', '-b:a', '273000', '-f', 'dts', '-', data=(pcm.T.astype('<i4') << 8).tobytes())


def decode(stream, *a):
    return np.frombuffer(ffmpeg('-flags', 'bitexact', *a, '-f', 'dts', '-i', '-', '-f', 's32le', '-c:a', 'pcm_s32le', '-', data=stream), '<i4').reshape(-1, 2).T.astype(np.int64) >> 8


def sound(seconds, start, tone):
    t = np.arange(round(seconds * 48000)) / 48000; f = t % 1
    loud = np.where(t >= start, np.sin(np.pi * np.minimum(f, .1) / .1) ** 2, np.sin(np.pi * np.minimum(t, tone) / max(tone, 1)) ** 2 if tone else 0)
    s = .1 * loud * np.sin(2 * np.pi * 1000 * t)
    return np.round(np.stack([s, s * .7]) * (1 << 23)).astype(np.int64)


if __name__ == '__main__':
    out, (seconds, start, tone) = sys.argv[1], (*map(float, sys.argv[2:]), 0.)[:3]
    pcm = sound(seconds, start, tone); c = core(pcm); low = decode(c, '-core_only', '1')
    size = (((c[5] & 3) << 12) | (c[6] << 4) | (c[7] >> 4)) + 1; units = len(c) // size
    assert len(c) == units * size and low.shape[1] >= units * N, (len(c), size, low.shape)
    lag = max(range(0, 1200), key=lambda d: int((pcm[0, -96000:-2000] * low[0, pcm.shape[1] - 96000 + d:pcm.shape[1] - 2000 + d]).sum())) if pcm[:, -96000:].any() else 0
    want = np.pad(pcm, ((0, 0), (lag, N)))[:, :units * N]
    result = b''.join(c[i * size:(i + 1) * size] + extension((want - low[:, :units * N])[:, i * N:(i + 1) * N]) for i in range(units))
    open(out, 'wb').write(result)
    back = decode(result)
    print(f'{units} units, core {size} bytes, smallest unit {min(len(u) for u in result.split(c[:4])[1:]) + 4}, {len(result)} bytes, core delay {lag} samples, lossless: {back.shape[1] >= want.shape[1] and bool((back[:, :want.shape[1]] == want).all())}')
