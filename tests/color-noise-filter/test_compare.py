"""Checks compare.py with made-up captures: the strip as ffmpeg decodes it, with known faults, in a random byte layout.

usage: python3 test_compare.py videos/hdr10.mkv
"""
import contextlib, io, itertools, os, random, sys, tempfile
import numpy as np
import compare as C

video = sys.argv[1]; ry, rc = C.decoded(video); random.seed(5)


def smoothed(c, share):
    """every sample moved toward the average of its neighbors, as the chip's filter does"""
    p = np.pad(c.astype(float), ((0, 0), (1, 1), (1, 1)), "edge"); around = (p[:, :-2, 1:-1] + p[:, 2:, 1:-1] + p[:, 1:-1, :-2] + p[:, 1:-1, 2:]) / 4
    return c + share * (around - c)


def made(n, share=0., repeat=True):
    c = smoothed(rc[n], share); big = np.repeat(np.repeat(c, 2, 1), 2, 2)
    if not repeat:  # blended sideways: the pixels between the samples are other ones, the samples stay
        big[:, :, 1:-1:2] = (big[:, :, 0:-2:2] + big[:, :, 2::2]) / 2
    return np.round(np.stack([ry[n].astype(float), *big], -1)).astype(np.int64)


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


SAME = "brightness: 100.000 %"; torn = made(4); torn[100:] = made(5)[100:]; other = made(5); other[:, C.GRAIN[0]:C.GRAIN[1]] = other[::-1, C.GRAIN[0]:C.GRAIN[1]]; bad = 0
for name, p, want, never in [
        ("nothing changed", made(2), [SAME, "100.0 % of the samples", "largest 0", "grain: 100 %", "picture 3 of"], []),
        ("nothing changed, blended sideways", made(9, repeat=False), [SAME, "100.0 % of the samples", "largest 0", "grain: 100 %"], []),
        ("color smoothed a little", made(6, .1), [SAME, "strength of the color grain: 9"], ["grain: 100 %", "largest 0"]),
        ("color smoothed a lot", made(6, .6), [SAME, "strength of the color grain: 6"], ["largest 0"]),
        ("between two pictures", torn, [SAME, "100.0 % of the samples", "picture 5, 6 of"], []),
        ("a picture that is not in the video", other, ["none of the"], ["grain:"]),
        ("another video", made(5)[:, ::-1], ["this is not the test video"], [])]:
    out = answer(p); miss = [w for w in want if w not in out] + [f"has {w}" for w in never if w in out]
    bad += bool(miss); print("ok   " if not miss else "WRONG", name, *(["-", miss, out] if miss else []))
sys.exit(f"{bad} wrong" if bad else print("all right"))
