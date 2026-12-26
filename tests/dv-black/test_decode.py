"""Made-up captures with known offsets, in several layouts: decode.py has to give the offsets back, and refuse a converted picture.

usage: python3 test_decode.py patches.json
"""
import contextlib, io, itertools, os, random, sys, tempfile
import numpy as np
import decode as D

js = sys.argv[1]; box, val = D.patches(js); exp = D.expected_dv(val); random.seed(3); rng = np.random.default_rng(3); bad = 0; runs = 0


def store(px, order, stride):
    n = px.shape[-1]; raw = px.reshape(D.LINES, -1)
    if order == "8 reversed": raw = raw.reshape(D.LINES, -1, 8)[:, :, ::-1].reshape(D.LINES, -1)
    if order == "16 reversed": raw = raw.reshape(D.LINES, -1, 16)[:, :, ::-1].reshape(D.LINES, -1)
    if order == "halves of 16 swapped": raw = np.roll(raw.reshape(D.LINES, -1, 16), 8, -1).reshape(D.LINES, -1)
    return np.pad(raw, ((0, 0), (0, stride - 3840 * n)))


def program(kind, raw):
    """the whole program, as called on test day: what it prints for one and for two captures"""
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "x.bin"); raw.tofile(p); out = io.StringIO(); old = sys.argv; sys.argv = ["decode.py", kind, js, p, p]
        try:
            with contextlib.redirect_stdout(out):
                D.main()
        finally:
            sys.argv = old
    return out.getvalue()


print("greys 64..72:", np.round(exp[:9, 0], 1), "chroma of greys: max", np.abs(exp[:80, 1:] - 2048).max().round(3))
for perm in random.sample(list(itertools.permutations(range(6))), 9) + [(2, 3, 5, 0, 1, 4)]:
    for order in D.ORDERS:
        off = random.choice([(-3, -2, 3), (0, 0, 0), (-2, 3, -4), (1, 0, 0)]); pt = random.randrange(2); flip = random.choice(D.FLIPS)
        px = rng.integers(0, 256, (D.LINES, 3840, 3), dtype=np.uint8)
        true = np.clip(np.round(exp) + off, 0, 4095).astype(int); true[0, 0] = 0
        for (t, b, l, r), v in zip(box, true):
            for odd in (0, 1):
                w = v[0]; c = v[1 + (odd ^ pt)]; nib = [0] * 6
                for k, x in zip(perm, (w >> 8, w >> 4 & 15, w & 15, c >> 8, c >> 4 & 15, c & 15)):
                    nib[k] = x
                px[t - 8:b + 8, l - 8 + odd:r + 8:2] = [(nib[2 * i] << 4 | nib[2 * i + 1]) ^ flip[i] for i in range(3)]
        raw = store(px, order, random.choice([11520, 15360])); e, f = D.dv(raw, box, val); g = f[0]; m = (g[4] - e)[1:].mean(0)
        want = np.array(off) + (true - off - exp)[1:].mean(0); runs += 1; nxt, verdict = D.judge("dv", f, g[4], e)
        ok = np.abs(m - want).max() < 0.1 and "not clear" not in verdict and ("too dark" in verdict) == (off[0] < -1) and ("right to" in verdict) == (off[0] == 0 or off[0] == 1)
        said = program("dv", raw); ok = ok and said.count("RESULT: " + verdict) == 2 and "worst of all" in said
        if not ok:
            bad += 1; print("WRONG", perm, order, flip, off, "->", g[1:4], m.round(2), verdict)

print("Dolby Vision done", runs, "wrong", bad)
sdr = D.pq_inv((val[:, 0] - 64) / 876); sdr = 64 + 876 * np.clip(sdr * 10000 / 300, 0, 1) ** (1 / 2.4)  # what a conversion to SDR does to the greys
for order in D.ORDERS:
    for end, low, sign in itertools.product(("big", "little"), (0, 2), (0, 512)):
        for what in ("exact", "one lower", "8 bits", "converted"):
            perm = random.choice(list(itertools.permutations(range(3)))); px = rng.integers(0, 256, (D.LINES, 3840, 4), dtype=np.uint8)
            true = val.astype(int).copy()
            if what == "one lower": true[1:80, 0] -= 1
            if what == "8 bits": true = true // 4 * 4
            if what == "converted": true[:, 0] = np.round(sdr); true[:, 1:] = 512 + (true[:, 1:] - 512) // 2
            for (t, b, l, r), v in zip(box, true):
                w = 0
                for k, x in zip(perm, (v[0], v[1] ^ sign, v[2] ^ sign)):
                    w |= int(x) << (low + 10 * k)
                px[t - 8:b + 8, l - 8:r + 8] = list(w.to_bytes(4, end))
            raw = store(px, order, 15360); e, f = D.ten_bit(raw, box, val); g = f[0]; nxt, verdict = D.judge("hdr10", f, g[4], e); runs += 1
            ok = {"exact": verdict.startswith("exact"), "one lower": verdict.startswith("right to within"), "8 bits": "Only 8 bits" in verdict, "converted": verdict.startswith("not clear")}[what]
            ok = ok and (what == "converted" or np.array_equal(g[4], true))
            if (low, sign) == (0, 512) or what == "converted":
                ok = ok and program("hdr10", raw).count("RESULT: " + verdict) == 2
            if not ok:
                bad += 1; print("WRONG", order, end, low, sign, what, "->", g[1:4], round(g[0], 2), nxt, verdict)
print(f"{runs} made-up captures, {bad} read wrongly")
sys.exit(bad > 0)
