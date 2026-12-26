"""Reads a capture made with capture.sh and compares it with what the test file should give.

usage: python3 decode.py dv|hdr10|sdr patches.json CAPTURE.bin[.gz]... [--all]     (several captures: a line for each at the end)

dv:  display-led Dolby Vision carries 12-bit samples in 8-bit RGB: each pixel holds all 12 bits of I and 12 bits of P or T in
     turn. The order of the six half-bytes, and of the bytes in memory, is found by trying all of them against the test file.
hdr10, sdr: Y, Cb, Cr with 10 bits each in 4 bytes. The right values are those of the test file itself.
"""
import gzip, itertools, json, sys
import numpy as np

LINES = 248
WIDTH = 3840  # pixels in a line of the output
ORDERS = {"as is": None, "8 reversed": (8, slice(None, None, -1)), "16 reversed": (16, slice(None, None, -1)), "halves of 16 swapped": (16, list(range(8, 16)) + list(range(8)))}


def pq(x):  # linear 0..1 (10,000 nits) to signal
    x = np.maximum(x, 0) ** 0.1593017578125
    return ((0.8359375 + 18.8515625 * x) / (1 + 18.6875 * x)) ** 78.84375


def pq_inv(e):
    e = np.maximum(e, 0) ** (1 / 78.84375)
    return (np.maximum(e - 0.8359375, 0) / (18.8515625 - 18.6875 * e)) ** (1 / 0.1593017578125)


def expected_dv(p):
    """12-bit I, P, T of 10-bit BT.2020 PQ Y'CbCr, with the matrices Fire OS's Dolby library gives the chip"""
    y = (p[:, 0] - 64) / 876; cb = (p[:, 1] - 512) / 896; cr = (p[:, 2] - 512) / 896
    rgb = np.stack([y + 1.4746 * cr, y - 0.16455 * cb - 0.57135 * cr, y + 1.8814 * cb], -1)
    lms = pq_inv(np.clip(rgb, 0, 1)) @ (np.array([[1688, 2146, 262], [683, 2951, 462], [99, 309, 3688]]) / 4096).T
    a, b = 17128 / 16384, -372 / 16384
    lms = pq(lms @ np.array([[a, b, b], [b, a, b], [b, b, a]]))
    # greys: exactly P = T = 0
    ipt = lms @ np.array([[.4, .4, .2], [4.455, -4.851, .396], [.8056, .3572, -1.1628]]).T
    black = pq(np.zeros(1))[0]
    ipt[:, 0] = (ipt[:, 0] - black) / (1 - black) if black > 1e-6 else ipt[:, 0]
    return ipt * 4095 + [0, 2048, 2048]


def patches(js):
    j = json.load(open(js)); box = []; val = []
    for top, row in zip(j["tops"], j["rows"]):
        for i, v in enumerate(row):
            box.append((top + 8, top + j["h"] - 8, i * j["w"] + 8, (i + 1) * j["w"] - 8)); val.append(v)
    return box, np.array(val, float)


def reorder(raw, how):
    if how is None:
        return raw
    n, ix = how
    return raw[:, :raw.shape[1] // n * n].reshape(raw.shape[0], -1, n)[:, :, ix].reshape(raw.shape[0], -1)


def modal(a):
    """most common value of a patch, as bytes, and its share"""
    n = a.shape[-1]; v, c = np.unique(a.reshape(-1, n) @ (256 ** np.arange(n)[::-1]), return_counts=True); k = c.argmax()
    return [int(v[k]) >> 8 * (n - 1 - i) & 255 for i in range(n)], c[k] / c.sum()


def read(path):
    raw = np.frombuffer(gzip.open(path).read(), np.uint8) if path.endswith(".gz") else np.fromfile(path, np.uint8); stride = raw.size // LINES
    if raw.size % LINES or stride < WIDTH * 3:
        raise SystemExit(f"{raw.size} bytes is not {LINES} lines of {WIDTH} pixels")
    return raw.reshape(LINES, stride)


def sample(raw, how, box, n):
    px = reorder(raw, how)[:, :WIDTH * n].astype(np.int64)
    if px.shape[1] < WIDTH * n:
        return None
    px = px.reshape(LINES, WIDTH, n); ev, od, same = [], [], []
    for t, b, l, r in box:
        e, s1 = modal(px[t:b, l:r:2]); o, s2 = modal(px[t:b, l + 1:r:2]); ev.append(e); od.append(o); same.append(min(s1, s2))
    return np.array(ev), np.array(od), np.array(same)


FLIPS = ((0, 0, 0), (128, 0, 128), (128, 128, 0), (0, 128, 128))  # the chip may carry two of the three bytes as signed numbers


def dv(raw, box, val):
    exp = expected_dv(val); found = []
    for name, how in ORDERS.items():
        s = sample(raw, how, box, 3)
        if s is None:
            continue
        for flip in FLIPS:
            ev, od, same = s[0] ^ flip, s[1] ^ flip, s[2]
            nib = [np.stack([a[:, k // 2] >> (4 if k % 2 == 0 else 0) & 15 for k in range(6)], -1) for a in (ev, od)]
            for perm in itertools.permutations(range(6)):
                w = [n[:, perm[0]] * 256 + n[:, perm[1]] * 16 + n[:, perm[2]] for n in nib]
                err = np.abs(np.stack(w) - exp[:, 0]).mean()
                if err > 60:
                    continue
                c = [n[:, perm[3]] * 256 + n[:, perm[4]] * 16 + n[:, perm[5]] for n in nib]
                for pt in (0, 1):
                    e2 = np.abs(c[pt] - exp[:, 1]).mean() + np.abs(c[1 - pt] - exp[:, 2]).mean()
                    found.append((err + e2, name, perm, ("P first" if pt == 0 else "T first") + (f", signed {flip}" if any(flip) else ""),
                                  np.stack([(w[0] + w[1]) / 2, c[pt], c[1 - pt]], -1), same, np.abs(w[0] - w[1]).max(), flip, pt))
    return exp, sorted(found, key=lambda f: f[0])


def ten_bit(raw, box, val):
    exp = val.copy(); found = []
    for name, how in ORDERS.items():
        s = sample(raw, how, box, 4)
        if s is None:
            continue
        for end in ("big", "little"):
            sh = np.array([24, 16, 8, 0] if end == "big" else [0, 8, 16, 24]); ev, od = ((a << sh).sum(-1) for a in s[:2])
            for low in (0, 2):  # where the two unused bits are
                f = [np.stack([a >> (low + 10 * k) & 1023 for k in range(3)], -1) for a in (ev, od)]
                for perm in itertools.permutations(range(3)):
                    for sign in (0, 512):
                        e, o = ([x[:, perm[0]], x[:, perm[1]] ^ sign, x[:, perm[2]] ^ sign] for x in f); m = (np.stack(e, -1) + np.stack(o, -1)) / 2
                        found.append((np.abs(m - exp).mean(), f"{name}, {end}-endian", perm, f"unused bits {'low' if low else 'high'}" + (", signed colour" if sign else ""), m, s[2], np.abs(e[0] - o[0]).max(), name, end, low, sign))
    return exp, sorted(found, key=lambda f: f[0])


def judge(kind, found, got, exp):
    """what the numbers say, with the layout's margin over the next one that gives other values"""
    score = found[0][0]; rest = [f[0] for f in found[1:] if np.abs(f[4] - got).max() > 0]; nxt = rest[0] if rest else None
    d = got - exp; m = d[1:80, 0]
    if kind == "dv":
        if score > 12 or (nxt is not None and nxt < 2 * score):
            return nxt, "not clear, the layout is not certain"
        if m.mean() < -1:
            return nxt, "too dark"
        if abs(m.mean()) <= 1 and abs(d[0, 0]) <= 1:
            return nxt, "right to within one step of 4096"
        return nxt, "off, but not too dark"
    if score > 25 or (nxt is not None and nxt < 1.5 * score):
        return nxt, "not clear: another picture, or converted to another format on the way (HDR10 to SDR, or to Dolby Vision)"
    eight = " Only 8 bits arrive (every value is a multiple of 4)." if (got[:80, 0] % 4 == 0).all() else ""
    if np.abs(d).max() == 0:
        return nxt, "exact, every value as in the file"
    if np.abs(d).max() <= 1:
        return nxt, "right to within one step of 1024." + eight
    return nxt, f"off by up to {np.abs(d).max():.0f} steps of 1024." + eight


def main():
    args = [a for a in sys.argv[1:] if a != "--all"]
    if len(args) < 3 or args[0] not in ("dv", "hdr10", "sdr"):
        raise SystemExit(__doc__)
    kind, js, paths = args[0], args[1], args[2:]; box, val = patches(js); lines = []
    names = ("I", "P", "T") if kind == "dv" else ("Y", "Cb", "Cr"); n = 40; grey = np.r_[1:2 * n]
    for path in paths:
        raw = read(path)
        exp, found = (dv if kind == "dv" else ten_bit)(raw, box, val)
        print(f"== {path}")
        if not found:
            lines.append((path, None, "no layout gives the test file's picture. Is the test file playing, in the right format, without a menu?")); print("RESULT:", lines[-1][2]); continue
        score, order, perm, first, got, same, odd = found[0][:7]; d = got - exp; nxt, verdict = judge(kind, found, got, exp)
        print(f"layout: bytes {order}, order {perm}, {first}; mean error {score:.2f}, next best {'none' if nxt is None else f'{nxt:.2f}'}")
        print(f"patches with one single value: {(same == 1).sum()} of {len(same)} (worst {same.min():.3f}); brightness differs between even and odd pixels by at most {odd}")
        print("code  should be  measured  difference   " + "  ".join(names[1:]) + " difference")
        for i in (range(len(val)) if "--all" in sys.argv else list(range(0, 21)) + list(range(24, 80, 5))):
            print(f"{val[i, 0]:4.0f} {exp[i, 0]:9.1f} {got[i, 0]:9.1f} {d[i, 0]:+10.1f}   {d[i, 1]:+6.1f} {d[i, 2]:+6.1f}")
        m = d[grey, 0]; c = d[2 * n:]
        print(f"black: {got[0, 0]:.1f} (should be {exp[0, 0]:.1f})")
        print(f"greys above black: mean {m.mean():+.2f}, from {m.min():+.1f} to {m.max():+.1f}; colour channels {d[grey, 1].mean():+.2f} and {d[grey, 2].mean():+.2f}")
        print(f"colours: brightness {c[:, 0].mean():+.2f}, {names[1]} {c[:, 1].mean():+.2f}, {names[2]} {c[:, 2].mean():+.2f}; largest difference {np.abs(c).max():.1f}")
        print("RESULT:", verdict); lines.append((path, (got[0, 0] - exp[0, 0], m.mean(), np.abs(m).max(), np.abs(d[:, 1:]).mean(), np.abs(d).max()), verdict))
    if len(paths) > 1:
        print(f"\n{'capture':32} {'black':>7} {'greys mean':>11} {'worst':>7} {'colour mean':>12} {'worst of all':>13}")
        for path, v, t in lines:
            print(f"{path.replace(chr(92), '/').split('/')[-1]:32} " + (f"{v[0]:+7.1f} {v[1]:+11.2f} {v[2]:7.1f} {v[3]:12.2f} {v[4]:13.1f}" if v else t))


if __name__ == "__main__":
    main()
