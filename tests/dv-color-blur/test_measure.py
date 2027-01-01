"""Made-up captures with known blurs, in several byte layouts: measure.py has to give the weights back.

usage: python3 test_measure.py videos/dv-p81.mkv
"""
import itertools, random, sys
import numpy as np
import measure as M
D = M.D


def capture(y, c, side, lines, order, perm, flip, pt, one_color=False):
    """the bytes of a Dolby Vision capture: 4:2:0 to 4:2:2 with the given up-down weights, blurred sideways, then converted to I, P and T"""
    c = c - 512.; n = len(side) // 2; up = np.empty((2, M.L, M.W // 2)); p = np.pad(c, ((0, 0), (1, 1), (0, 0)), "edge")
    for odd in (0, 1):
        up[:, odd::2] = sum(v * p[:, j:j + M.L // 2] for j, v in enumerate(lines[odd]))
    p = np.pad(up, ((0, 0), (0, 0), (n, n)), "edge"); c = 512 + sum(v * p[:, :, j:j + M.W // 2] for j, v in enumerate(side)); c = c[[1, 1]] if one_color else c
    v = np.stack([y.astype(float), *(np.repeat(a, 2, 1) for a in c)], -1); px = np.empty((M.L, M.W, 3), int)
    for k in range(0, M.L, 31):
        px[k:k + 31] = np.clip(np.round(D.expected_dv(v[k:k + 31].reshape(-1, 3))), 0, 4095).reshape(-1, M.W, 3)
    i = px[:, :, 0]; x = np.where((np.arange(M.W) % 2 == pt)[None], px[:, :, 1], px[:, :, 2]); nib = [None] * 6
    for k, q in zip(perm, (i >> 8, i >> 4 & 15, i & 15, x >> 8, x >> 4 & 15, x & 15)):
        nib[k] = q
    raw = np.stack([(nib[2 * k] << 4 | nib[2 * k + 1]) ^ flip[k] for k in range(3)], -1).astype(np.uint8).reshape(M.L, -1); raw = raw.reshape(M.L, -1, 16)
    return {"8 reversed": raw.reshape(M.L, -1, 8)[:, :, ::-1], "16 reversed": raw[:, :, ::-1], "halves of 16 swapped": np.roll(raw, 8, -1)}.get(order, raw).reshape(M.L, -1)


def main():
    ry, rc = M.decoded(sys.argv[1]); random.seed(1); bad = 0
    cube = [.026, -.066, .104, .869, .101, -.067, .026]; exact = [0, 0, 0, 1, 0, 0, 0]; soft = [0, 0, .25, .5, .25, 0, 0]; moved = [0, 0, 0, .5, .5, 0, 0]
    own, half, low = [(0, 1, 0), (0, .5, .5)], [(0, 1, 0), (0, .5, .5)], [(.25, .75, 0), (0, .75, .25)]
    cases = [("as measured", cube, own), ("exact", exact, own), ("1-2-1 blur", soft, half), ("half a column to the left", moved, own), ("as measured, half a line too low", cube, low)]
    for k, (name, side, lines) in enumerate(cases):
        order = list(D.ORDERS)[k % len(D.ORDERS)]; how = order, random.choice(list(itertools.permutations(range(6)))), random.choice(D.FLIPS), k % 2; f = 2 * k + 1
        raw = capture(ry[f], rc[f], side, lines, *how); got, n, layout = M.read(raw, ry, rc, None); w, ud = got["Cb and Cr"]
        gap = np.abs(w[1:-1] - side).max(), max(np.abs(ud[o][3:6] - sum(side) * np.array(lines[o])).max() for o in (0, 1)); ok = n == f and max(gap) < .006
        bad += not ok; print("ok   " if ok else "WRONG", f"{name}: picture {n + 1}, largest error sideways {gap[0]:.4f}, up-down {gap[1]:.4f}")
        cut = np.zeros_like(raw); cut[:, :M.EDGE * 3] = raw[:, :M.EDGE * 3]; w = M.read(cut, ry, rc, None)[0]["Cb and Cr"][0]; ok = np.abs(w[1:-1] - side).max() < .006  # without the grain
        bad += not ok; print("ok   " if ok else "WRONG", f"{name}, without the grain: {np.abs(w[1:-1] - side).max():.4f}")
    raw = capture(ry[3], rc[3], cube, own, *how, one_color=True); got, _, layout = M.read(raw, ry, rc, how); gap = max(np.abs(w[1:-1] - cube).max() for w, _ in got.values())
    ok = layout is None and set(got) == {"P, made from Cr", "T, made from Cr"} and gap < .02; bad += not ok
    print("ok   " if ok else "WRONG", f"Cr used for both colors: {', '.join(got)}; largest error {gap:.4f}")
    print("all right" if not bad else f"{bad} wrong"); sys.exit(bad > 0)


if __name__ == "__main__":
    main()
