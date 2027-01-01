"""Checks compare.py with made-up captures: the patches as ffmpeg decodes them, converted or not, in a random byte layout.

usage: python3 test_compare.py videos/ntsc-480p24.mkv [videos/pal-576p25.mkv]
"""
import contextlib, io, itertools, os, random, sys, tempfile
import numpy as np
import compare as C

random.seed(7)


def made(patches, h, width):
    """248 lines of the output, the patches enlarged, something else below"""
    line = np.minimum((np.arange(C.D.LINES) + .5) * h / (width * 9 / 16), C.LINES + 1).astype(int); column = ((np.arange(width) + .5) * C.W / width).astype(int) // C.PATCH
    p = np.round(patches)[column][None].repeat(C.D.LINES, 0); p[line >= C.LINES] = (400, 512, 512); return p.astype(np.int64)


def pack(p):
    low, sign, word = random.choice((0, 2)), random.choice((0, 512)), 0
    for place, k in enumerate(random.choice(list(itertools.permutations(range(3))))):
        word = word | (p[..., k] ^ (sign if k else 0)) << (low + 10 * place)
    raw = np.stack([word >> s & 255 for s in random.choice(((24, 16, 8, 0), (0, 8, 16, 24)))], -1).astype(np.uint8).reshape(C.D.LINES, -1)
    return C.D.reorder(raw, C.D.ORDERS[random.choice(list(C.D.ORDERS))])


def answer(video, raw):
    with tempfile.TemporaryDirectory() as d:
        f = os.path.join(d, "x.bin"); raw.tofile(f); out = io.StringIO(); sys.argv = ["", video, f]
        try:
            with contextlib.redirect_stdout(out):
                C.main()
        except SystemExit as e:
            return str(e)
        return out.getvalue()


bad = 0
# Delta E: two pairs of the published test data for CIEDE2000 (Sharma, Wu, Dalal), given as Lab
real, C.lab = C.lab, lambda p: p
for p, q, want in (((50, 2.6772, -79.7751), (50, 0, -82.7485), 2.0425), ((60.2574, -34.0099, 36.2677), (60.4626, -34.1751, 39.4387), 1.2644), ((22.7233, 20.0904, -46.694), (23.0331, 14.973, -42.5619), 2.0373), ((50, 2.5, 0), (50, 0, -2.5), 4.3065)):
    e = C.delta_e(np.array([p], float), np.array([q], float))[0]; bad += abs(e - want) > 1e-3; print("ok   " if abs(e - want) <= 1e-3 else "WRONG", f"Delta E {want}: {e:.4f}")
C.lab = real
for video in sys.argv[1:]:
    file, h = C.decoded(video); right = C.convert(file); half = (file + right) / 2; swapped = right[:, [0, 2, 1]]
    for name, p, width, want in [
            ("converted, 1080p", right, 1920, ["(1080p output)", " converted to BT.709; off from BT.709 by at most 0."]),
            ("converted, 2160p", right, 3840, ["(2160p output)", " converted to BT.709"]),
            ("not converted, 1080p", file, 1920, ["not converted: the values of the DVD"]),
            ("not converted, 2160p", file, 3840, ["not converted: the values of the DVD"]),
            ("half converted", half, 1920, ["neither"]),
            ("another picture", swapped[::-1], 1920, ["this is not the test video"])]:
        out = answer(video, pack(made(p, h, width))); miss = [w for w in want if w not in out]; bad += bool(miss)
        print("ok   " if not miss else "WRONG", f"{h}p, {name}", *(["missing:", miss, out] if miss else []))
sys.exit(f"{bad} wrong" if bad else print("all right"))
