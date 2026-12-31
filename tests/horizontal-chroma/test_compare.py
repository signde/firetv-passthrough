"""Checks compare.py with made-up captures: the strip as ffmpeg decodes it, with known faults, in a random byte layout.

usage: python3 test_compare.py videos/hdr10.mkv
"""
import contextlib, io, itertools, os, random, sys, tempfile
import numpy as np
import compare as C

ry, rc = C.decoded(sys.argv[1]); random.seed(5)
# the weights of the decoded lines (columns) at -1, 0 and +1 for the first and the second of the two pixels that share a color sample
BLENDED, REPEATED, CENTERED = ((0, 1, 0), (0, .5, .5)), ((0, 1, 0), (0, 1, 0)), ((.25, .75, 0), (0, .75, .25))


def enlarge(c, weights, axis):
    c = np.moveaxis(c, axis, 0); p = np.concatenate([c[:1], c, c[-1:]]); out = np.empty((2 * len(c), *c.shape[1:]))
    for k, w in enumerate(weights):
        out[k::2] = sum(q * p[j:j + len(c)] for j, q in enumerate(w))
    return np.moveaxis(out, 0, axis)


def made(n, up=BLENDED, side=BLENDED):
    return np.round(np.stack([ry[n].astype(float), *enlarge(enlarge(rc[n].astype(float), up, 1), side, 2)], -1)).astype(np.int64)


def pack(p):
    low, sign, word = random.choice((0, 2)), random.choice((0, 512)), 0
    for place, k in enumerate(random.choice(list(itertools.permutations(range(3))))):
        word = word | (p[..., k] ^ (sign if k else 0)) << (low + 10 * place)
    raw = np.stack([word >> s & 255 for s in random.choice(((24, 16, 8, 0), (0, 8, 16, 24)))], -1).astype(np.uint8).reshape(C.L, -1)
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


video = sys.argv[1]; torn = made(4); torn[100:] = made(5)[100:]; bad = 0; SAME = "brightness: 100.000 %"
for name, p, want in [
        ("nothing changed", made(2), [SAME, "up-down right, sideways right", "picture 3 of"]),
        ("color repeated sideways", made(9, side=REPEATED), [SAME, "up-down right, sideways 0.5", "pixel too far right", "picture 10 of"]),
        ("color placed as centered up and down", made(6, up=CENTERED), [SAME, "up-down 0.5"]),
        ("between two pictures", torn, [SAME, "up-down right, sideways right", "picture 5, 6 of"]),
        ("another picture", made(5)[:, ::-1], ["this is not the test video"])]:
    out = answer(p); miss = [w for w in want if w not in out]; bad += bool(miss); print("ok   " if not miss else "WRONG", name, *(["missing:", miss, out] if miss else []))
sys.exit(f"{bad} wrong" if bad else print("all right"))
