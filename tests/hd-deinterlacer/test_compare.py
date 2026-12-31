"""Checks compare.py with made-up captures: the strip as ffmpeg decodes it, with known faults, in a random byte layout.

usage: python3 test_compare.py videos/h264.mkv
"""
import contextlib, io, itertools, os, random, sys, tempfile
import numpy as np
import compare as C
from pattern import *

ry, rc = decoded(sys.argv[1]); random.seed(5)
# (up-down, sideways): the weights of the decoded lines (columns) at -1, 0 and +1 for the first and the second of the two pixels that share a color sample
CENTERED, HIGH, LOW = ((.25, .75, 0), (0, .75, .25)), ((0, 1, 0), (0, .5, .5)), ((.5, .5, 0), (0, 1, 0))
LEVEL, REPEATED = HIGH, ((0, 1, 0), (0, 1, 0))


def enlarge(c, weights, axis):
    c = np.moveaxis(c, axis, 0); p = np.concatenate([c[:1], c, c[-1:]]); out = np.empty((2 * len(c), *c.shape[1:]))
    for k, w in enumerate(weights):
        out[k::2] = sum(q * p[j:j + len(c)] for j, q in enumerate(w))
    return np.moveaxis(out, 0, axis)


def made(n, up=CENTERED, side=LEVEL, soft=0.):
    y = ry[n].astype(float); y += soft * (np.roll(y, 1, 0) + np.roll(y, -1, 0) - 2 * y); return np.round(np.stack([y, *enlarge(enlarge(rc[n].astype(float), up, 1), side, 2)], -1)).astype(np.int64)


def converted(p):
    """like a video that a server has converted: no pixel is safe, not even in the flat patches"""
    r = np.random.default_rng(3); return np.clip(np.rint(p + r.normal(0, 2, p.shape) + r.normal(0, 2, (1, W, 3))).astype(np.int64), 64, 960)


def pack(p):
    full = np.tile(np.array([64, 512, 512]), (C.D.LINES, W, 1)); full[:L] = p; low, sign = random.choice((0, 2)), random.choice((0, 512)); word = 0
    for place, k in enumerate(random.choice(list(itertools.permutations(range(3))))):
        word = word | (full[..., k] ^ (sign if k else 0)) << (low + 10 * place)
    raw = np.stack([word >> s & 255 for s in random.choice(((24, 16, 8, 0), (0, 8, 16, 24)))], -1).astype(np.uint8).reshape(C.D.LINES, -1)
    return C.D.reorder(raw, C.D.ORDERS[random.choice(list(C.D.ORDERS))])


def answer(p):
    with tempfile.TemporaryDirectory() as d:
        f = os.path.join(d, "x.bin"); pack(p).tofile(f); out = io.StringIO(); sys.argv = ["", video, f]
        try:
            with contextlib.redirect_stdout(out):
                C.main()
        except SystemExit as e:
            return str(e)
        return out.getvalue()


video = sys.argv[1]; torn = made(12); torn[50:] = made(17)[50:]; bad = 0; SAME = "brightness: 100.000 %"
for name, p, want in [
        ("nothing changed", made(3), [SAME, "color:      100.00 %", "up-down right, sideways right", "picture 4 of", "line to line 0.0"]),
        ("color half a line too high", made(8, HIGH), [SAME, "up-down 0.50 line too high, sideways right", "color:      84."]),
        ("color half a line too low", made(20, LOW), [SAME, "up-down 0.50 line too low, sideways right"]),
        ("color repeated sideways", made(31, side=REPEATED), [SAME, "up-down right, sideways 0.50 pixel too far right"]),
        ("softened up-down", made(40, soft=.05), ["up-down right, sideways right", "largest difference "]),
        ("between two pictures", torn, [SAME, "color:      99.", "picture 13, 18 of"]),
        ("converted before it was played", converted(made(26, HIGH)), ["line too high, sideways right", "picture 27 of"]),
        ("another picture", made(5)[:, ::-1], ["this is not the test video"])]:
    for _ in range(4):  # byte layouts
        out = answer(p); miss = [w for w in want if w not in out]
        if name == "softened up-down" and SAME in out:
            miss.append("the softening")
        if miss:
            break
    bad += bool(miss); print("ok   " if not miss else "WRONG", name, *(["missing:", miss, out] if miss else []))
for p, q, e in (((50, 2.6772, -79.7751), (50, 0, -82.7485), 2.0425), ((22.7233, 20.0904, -46.6940), (23.0331, 14.9730, -42.5619), 2.0373), ((50, 2.5, 0), (73, 25, -18), 27.1492)):  # published test values
    bad += abs(C.delta_e(p, q) - e) > 1e-3
sys.exit(f"{bad} wrong" if bad else print("all right"))
