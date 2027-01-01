"""Reads captures of the two FEL videos: how far one color pixel of the base layer, or of the enhancement layer, spreads.

usage: python3 measure_fel.py CAPTURE.bin[.gz]...      (from ../dv-black/capture.sh NAME dv, while fel-base.mkv or fel-enhancement.mkv plays)

Both videos show single color lines, one color pixel wide or high, on flat gray. In fel-base.mkv they are in the 4K base layer and the
enhancement layer adds nothing. In fel-enhancement.mkv they are in the 1080p enhancement layer. "Exact" follows ETSI GS CCM 001: the
enhancement layer's color is enlarged to the size of the base layer's with the filters of Annex B and added. Then a line of the picture
without color of its own gets the 8-tap half-way filter. On the way to 4:2:2 nothing is filtered sideways.
"""
import os, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, "..", "dv-black"))
import decode as D
from measure import unpack

PATCH_TOP, PATCH_H, PATCH_W = 208, 32, 64  # flat patches, to find the byte order of a capture; the last one tells the videos apart
GRAY, STEP = 500, 50                       # brightness under the lines, and their height, in 10-bit codes
UP, SIDE = np.arange(-12, 13), np.arange(-6, 7)
LAYERS = {"base layer": 500, "enhancement layer": 700}
sign = lambda n: 1 - n % 2 * 2             # the lines go up and down in turn


def patches(last):
    d = [(24, 0), (-24, 0), (0, 24), (0, -24), (16, 16), (-16, -16), (20, -12)]
    return np.array([(int(round(v)), 512, 512) for v in np.linspace(64, 940, 24)] + [(y, 512 + u, 512 + v) for y in (120, 180, 300, 400, 600) for u, v in d] + [(last, 512, 512)], float)


def at(a, k):
    return a[np.clip(np.arange(len(a)) + k, 0, len(a) - 1)]


def weave(a, b):
    return np.stack([a, b], 1).ravel()


def eight(a):
    return weave(a, sum(w * at(a, k) for w, k in zip((22, 94, -524, 2456, 2456, -524, 94, 22), range(-3, 5))) / 4096)


def exact(layer):
    """up-down weights by line of the picture, sideways weights by color column of the 4:2:2 signal"""
    one = np.zeros(64); one[32] = 1
    if layer == "base layer":
        return eight(one)[64 + UP], one[32 + SIDE]
    return eight(weave((at(one, -1) + 3 * one) / 4, (3 * one + at(one, 1)) / 4))[128 + UP], eight(one)[64 + SIDE]


def channels(path):
    """which layer has the lines, and P and T"""
    raw = D.read(path); best = None; box = [(PATCH_TOP + 8, PATCH_TOP + PATCH_H - 8, i * PATCH_W + 8, (i + 1) * PATCH_W - 8) for i in range(60)]
    for layer, last in LAYERS.items():
        exp, found = D.dv(raw, box, patches(last)) if raw.size == D.LINES * D.WIDTH * 3 else (None, None)
        if found and abs(found[0][4][59, 0] - exp[59, 0]) < 60 and (best is None or found[0][0] < best[1][0]):
            best = layer, found[0]
    if best is None or best[1][0] > 12:
        raise SystemExit(f"{path}: this is not one of the FEL videos in display-led Dolby Vision at 2160p")
    f = best[1]; return best[0], *unpack(raw, (f[1], f[2], f[7], f[8]))[1:]


def measure(p, t):
    """{color: (size of a flat step, up-down weights, sideways weights)}, each set of weights with the sum 1"""
    out = {}
    for k, (name, c) in enumerate((("Cb", t), ("Cr", p))):  # Cb is read from T, Cr from P
        flat = [c[128:176, 2 * (768 + 96 * k + 24 * j) + 16:2 * (768 + 96 * k + 24 * j) + 32].mean() for j in (0, 1)]
        should = D.expected_dv(np.array([[GRAY, 512 + s * STEP * (k == 0), 512 + s * STEP * (k == 1)] for s in (1, -1)], float))[:, 2 - k]
        up = np.mean([c[4 * (32 + 12 * n) + UP, 96 * i + 20:96 * i + 76].mean(1) * sign(n + i) for i in range(8 * k, 8 * k + 8) for n in (0, 1)], 0)
        side = np.mean([c[40:88, 2 * (12 + 24 * n) + SIDE].mean(0) * sign(n) for n in range(20 * k, 20 * k + 20)], 0)
        out[name] = (flat[0] - flat[1]) / (should[0] - should[1]), up / up.sum(), side / side.sum()
    return out


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    for path in sys.argv[1:]:
        layer, p, t = channels(path); m = measure(p, t); ref = exact(layer); lines, columns = (2, 1) if layer == "base layer" else (4, 2)  # lines and columns that one color pixel covers
        print(f"\n{os.path.basename(path)}: color lines in the {layer}; flat color arrives at " + ", ".join(f"{n} {v[0] * 100:.1f} %" for n, v in m.items()))
        for title, i, size, where, cut in (("up-down, by line of the picture", 1, lines, UP, slice(5, -5)), ("sideways, by color column", 2, columns, SIDE, slice(1, -1))):
            print(f"  {title:34}" + " ".join(f"{j:+6d}" for j in where[cut]))
            for name, w in (("Cb", m["Cb"][i]), ("Cr", m["Cr"][i]), ("exact", ref[i - 1] / ref[i - 1].sum())):
                print(f"    {name:32}" + " ".join(f"{v + 0:+.3f}" for v in np.round(w[cut] * size, 3)))


if __name__ == "__main__":
    main()
