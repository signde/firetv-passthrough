"""compare.py FOLDER TRACKS: is every test track whole in the recordings of record.sh, and multiplied by nothing but one
volume? At 30 of 30 every sample must be the same, as far as the DAC's format holds it. Else each may differ by the rounding
(32-bit) or the dither (24- and 16-bit) only. For the track with changes in it: how long they take, and that none jumps."""
import re
import sys
from pathlib import Path
import numpy as np

# The test tracks (make_tracks.py) and their rates. The name's ending is the format an app sends.
SOURCES = {'b44.s32': 44100, 'c44.s32': 44100, 'a88.s32': 88200, 'a176.s32': 176400, 'a192.s32': 192000,
           'n44.s32': 44100, 'n48.s32': 48000, 'm44.s32': 44100, 'a48.s24': 48000}
STEP = {'s32': 1, 's24': 1 << 8, 's16': 1 << 16}  # the last bit of a format, as load gives it


def load(path, kind):
    """Stereo samples as the upper bits of 32."""
    raw = np.fromfile(path, dtype=np.uint8)
    if kind == 's16':
        return np.frombuffer(raw[:len(raw) // 4 * 4], '<i2').reshape(-1, 2).astype(np.int64) << 16
    if kind == 's32':
        return np.frombuffer(raw[:len(raw) // 8 * 8], '<i4').reshape(-1, 2).astype(np.int64)
    if kind == 's24':
        b = raw[:len(raw) // 6 * 6].reshape(-1, 3).astype(np.int64)
        return (((b[:, 0] | b[:, 1] << 8 | b[:, 2] << 16) ^ 0x800000) - 0x800000 << 8).reshape(-1, 2)
    raise ValueError(kind)


def offset(src, cap):
    """Frames of silence before the track, by correlation with its first part."""
    n, size = min(8192, len(cap)), 1 << 15
    a, b = src[:n].sum(1).astype(float), cap[:min(len(cap), 16384)].sum(1).astype(float)
    return int(np.argmax(np.fft.irfft(np.fft.rfft(b, size) * np.conj(np.fft.rfft(a, size)), size)[:8192]))


def gaps(cap):
    """The recording without silence that was put in between (the tracks have none), and where: [(frame, frames)]."""
    d = np.diff(np.r_[0, (~cap.any(1)).astype(int), 0])
    runs = zip(np.flatnonzero(d == 1), np.flatnonzero(d == -1))
    inside = [(int(s), int(e - s)) for s, e in runs if e - s >= 100 and s > 0 and e < len(cap)]
    keep = np.ones(len(cap), bool)
    for s, n in inside:
        keep[s:s + n] = False
    return cap[keep], inside


def one(src, cap, kind, full):
    """(ok, text) for one track at one volume."""
    cap, silent = gaps(cap)
    if silent:
        return False, f'{one(src, cap, kind, full)[1]}, but silence was put in at {silent}'
    at = offset(src, cap)
    cap = cap[at:at + len(src)]
    if len(cap) < len(src):
        return False, f'only {len(cap)} of {len(src)} frames'
    gains = [(src[:, c] * cap[:, c]).sum() / (src[:, c].astype(float) ** 2).sum() for c in (0, 1)]
    if full and not (src % STEP[kind]).any():
        wrong = int((src != cap).sum())
        return not wrong, f'{wrong} samples differ (volume {gains})' if wrong else 'every sample the same'
    if min(gains) <= 0:
        return False, 'silence'
    error = max(float(np.abs(cap[:, c] - src[:, c] * gains[c]).max()) / STEP[kind] for c in (0, 1))
    level = 20 * np.log10(gains)
    ok = error <= (0.52 if kind == 's32' else 1.6) and abs(level[0] - level[1]) < (0.05 if kind == 's16' else 0.01)
    return ok, f'{level[0]:.2f} dB, all {len(src)} frames, largest difference {error:.2f} of a step'


def change(src, cap, rate):
    """(ok, text) for the track during which the volume goes down and up again."""
    at = offset(src, cap)
    cap = cap[at:at + len(src)]
    if len(cap) < len(src):
        return False, f'only {len(cap)} of {len(src)} frames'
    ms = rate // 1000
    n = len(src) // ms * ms
    a, b = (x[:n].reshape(-1, ms * 2).astype(float) for x in (src, cap))
    g = (a * b).sum(1) / (a * a).sum(1)
    moving = (g > g.min() * 1.02) & (g < 0.995)
    runs = [int(e - s) for s, e in np.flatnonzero(np.diff(np.r_[0, moving, 0])).reshape(-1, 2)]
    jump = float(np.abs(np.diff(g)).max())
    ok = len(runs) == 2 and all(17 <= r <= 23 for r in runs) and jump < 0.08 and g[0] == 1 and g[-1] == 1
    return ok, (f'down to {20 * np.log10(g.min()):.2f} dB and back, each in {runs} ms, largest step {jump:.3f} of full '
                f'level per ms, all {len(src)} frames')


def main(folder, tracks):
    folder, tracks = Path(folder), Path(tracks)
    text, log = (folder / 'plays.txt').read_text(), (folder / 'usb_cap.log').read_text()
    plays = [(name, volume, got or name.split('.')[1])
             for name, volume, got in re.findall(r'^== (\S+) (\S+)(?: (\S+))?$', text, re.M)]
    caps = [(int(n), int(rate), kind) for n, rate, kind in re.findall(r'open (\d+): (\d+) Hz (\S+) 2 ch', log)]
    mine = {(SOURCES[name], got) for name, volume, got in plays if volume != 'mixer'}
    good, levels = [], {}
    for name, volume, got in plays:
        # Other sounds may have opened the mixer's stream before it.
        while caps and volume != 'mixer' and caps[0][1:] not in mine:
            print('opening {}: {} Hz {} (mixer)'.format(*caps.pop(0)))
        if not caps:
            print(f'{name} at {volume}: no recording: NOT OK')
            return False
        n, rate, kind = caps.pop(0)
        if volume == 'mixer':  # what the DAC doesn't take: played to its end, at the mixer's rate
            good.append(rate != SOURCES[name] and bool(re.search(rf'^== {re.escape(name)} mixer\nplaying .*\ndone after', text, re.M)))
            print(f"{name} refused by the DAC: opened at {rate} Hz {kind}, by the mixer: {'ok' if good[-1] else 'NOT OK'}")
            continue
        if (rate, kind) != (SOURCES[name], got):
            print(f'opening {n}: {rate} Hz {kind} instead of {name}: NOT OK')
            good.append(False)
            continue
        src, cap = load(tracks / name, name.split('.')[1]), load(folder / f'usb_cap.{n}.raw', kind)
        ok, said = change(src, cap, rate) if volume == 'change' else one(src, cap, kind, volume == '30')
        good.append(ok)
        print(f"{name}{'' if name.endswith(got) else ' as ' + got} at {volume}: {said}: {'ok' if ok else 'NOT OK'}")
        if ' dB' in said and volume.isdigit() and kind == 's32':
            levels[int(volume)] = float(said.split(' dB')[0])
    if any(c[1:] in mine for c in caps):
        print(f'{len(caps)} openings too many: NOT OK')
        good.append(False)
    order = [levels[v] for v in sorted(levels)]
    if order != sorted(set(order)):
        print("the volumes don't rise: NOT OK")
        good.append(False)
    print('PASS' if good and all(good) else 'NOT OK')
    return bool(good) and all(good)


if __name__ == '__main__':
    sys.exit(not main(*sys.argv[1:3]))
