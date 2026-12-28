"""make_tracks.py FOLDER: makes the test tracks, quiet noise (peak -90 dBFS; n44 and n48 -60) with every sample known."""
import sys
from pathlib import Path
import numpy as np


def noise(seed, frames, peak):
    return np.random.default_rng(seed).integers(-peak, peak + 1, size=(frames, 2), dtype=np.int64)


def main(folder):
    out = Path(folder)
    out.mkdir(parents=True, exist_ok=True)
    # 32-bit samples. The first number of each: its seed.
    for name, seed, rate, seconds in (('b44', 4, 44100, 3), ('c44', 7, 44100, 30), ('a88', 8, 88200, 3), ('a176', 9, 176400, 8),
                                      ('a192', 10, 192000, 8)):
        noise(seed, rate * seconds, 1 << 16).astype('<i4').tofile(out / (name + '.s32'))
    # 32-bit samples that fit in 16 bits, and in 24.
    for name, seed, rate, peak, bits in (('n44', 11, 44100, 32, 16), ('n48', 13, 48000, 32, 16), ('m44', 12, 44100, 256, 8)):
        (noise(seed, rate * 3, peak) << bits).astype('<i4').tofile(out / (name + '.s32'))
    # 24-bit packed.
    noise(5, 48000 * 3, 256).astype('<i4').view(np.uint8).reshape(-1, 4)[:, :3].tofile(out / 'a48.s24')


if __name__ == '__main__':
    main(sys.argv[1])
