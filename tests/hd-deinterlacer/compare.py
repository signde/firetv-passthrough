"""Compares captures of a 1080p test video, pixel by pixel, with what ffmpeg decodes from the same file.

usage: python3 compare.py VIDEO.mkv CAPTURE.bin[.gz]...

The captures come from ../dv-black/capture.sh NAME sdr, at a 1080p output. Nothing is enlarged there, so every brightness pixel
should be the decoded value itself. Color is stored at half size and a box fills in the pixels between. "Right" is the straight
line between the decoded samples, at the place where they belong: level with the pixel sideways, halfway between two lines.
Delta E is dE2000 for a BT.709 display with gamma 2.4. About 1 is the smallest difference that can be seen side by side.
"""
import os, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [os.path.join(HERE, "..", "dv-black"), HERE]
import decode as D
from pattern import *

NEAR = np.arange(-4, 5)  # color samples around the one that belongs to a pixel
D.WIDTH = W


def which(y, ry, band):
    """the picture of the loop that a band of 31 lines comes from, found by its grain, and how sure that is"""
    a, b = GRAIN["fine grain"]; g = y[band:band + 31, a + 8:b - 8]; g = g - g.mean(); r = ry[:, band:band + 31, a + 8:b - 8].astype(float); r -= r.mean((1, 2), keepdims=True)
    c = (r * g).sum((1, 2)) / np.sqrt((r ** 2).sum((1, 2)) * max((g ** 2).sum(), 1e-9)); return int(c.argmax()), c.max()


def capture(path, ry, rc):
    """brightness and color (from -512 to 511) of a capture. The flat patches give the byte order, the fine detail the order of neighboring pixels."""
    if len(raw := D.read(path)) != D.LINES or raw.size != D.LINES * W * 4:
        raise SystemExit(f"{path}: this is not a capture of a 1080p output")
    box = [(PATCH_TOP + 4, PATCH_TOP + PATCH_H - 4, i * PATCH_W + 4, (i + 1) * PATCH_W - 4) for i in range(EDGE // PATCH_W)]
    mid = lambda a, k, i: np.median(a[(PATCH_TOP + 4) // k:(PATCH_TOP + PATCH_H - 4) // k, (i * PATCH_W + 4) // k:((i + 1) * PATCH_W - 4) // k])
    _, found = D.ten_bit(raw, box, np.array([[mid(ry[0], 1, i), mid(rc[0, 0], 2, i), mid(rc[0, 1], 2, i)] for i in range(len(box))], float))
    if not found or found[0][0] > 12:
        raise SystemExit(f"{path}: this is not the test video, or it left the Cube as HDR10 or Dolby Vision")
    best = None
    for error, _, perm, _, _, _, _, order, end, low, sign in found:
        if error > found[0][0] + 2:  # a converted video isn't exact, not even in the flat patches
            break
        b = D.reorder(raw, D.ORDERS[order])[:L].reshape(L, W, 4).astype(np.int64) @ (1 << np.array([24, 16, 8, 0] if end == "big" else [0, 8, 16, 24]))
        f = [b >> (low + 10 * k) & 1023 for k in range(3)]; y = f[perm[0]].astype(float); sure = np.corrcoef(y[slice(*DETAIL), :EDGE].ravel(), ry[0][slice(*DETAIL), :EDGE].ravel())[0, 1]
        if best is None or sure > best[0]:
            best = sure, y, np.stack([(f[perm[k]] ^ sign) - 512. for k in (1, 2)])
    return best[1:]


def pictures(y, ry):
    """the picture every line comes from: a capture can fall between two of them"""
    ids = [which(y, ry, t)[0] for t in range(0, L, 31)]; u, v = ids[0], ids[-1]
    if set(ids) != {u, v} or u == v:
        return np.repeat(ids, 31)
    a, b = GRAIN["fine grain"]; e = [((y - ry[n])[:, a + 8:b - 8] ** 2).sum(1) for n in (u, v)]; cut = min(range(1, L), key=lambda k: e[0][:k].sum() + e[1][k:].sum())
    return np.where(np.arange(L) < cut, u, v)


def every_pixel(c):
    """decoded color (2, 62, 960) at every pixel, in the right place"""
    p = np.pad(c, ((0, 0), (1, 1), (0, 1)), "edge"); v = np.empty((2, L, W // 2 + 1)); v[:, ::2] = .25 * p[:, :-2] + .75 * p[:, 1:-1]; v[:, 1::2] = .75 * p[:, 1:-1] + .25 * p[:, 2:]
    o = np.empty((2, L, W)); o[..., ::2] = v[..., :-1]; o[..., 1::2] = (v[..., :-1] + v[..., 1:]) / 2; return o


def weights(samples, seen):
    a = np.column_stack([*np.concatenate(samples, 1), np.ones(sum(map(len, seen)))]); return np.linalg.lstsq(a, np.concatenate(seen), rcond=None)[0][:-1]


def position(cap, c):
    """how far the color is from its place: (lines too low, pixels too far right)"""
    up, side = [], []; rows = np.arange(UPDOWN[0] // 2 + 5, UPDOWN[1] // 2 - 5); cols = np.arange(8, EDGE // 2 - 8)
    for odd in (0, 1):
        tiles = [(t % 2, t * TILE) for t in range(EDGE // TILE)]
        up.append(weights([np.stack([c[k, rows + j, (x + TILE // 2) // 2] for j in NEAR]) for k, x in tiles], [cap[k][2 * rows + odd, x + 14:x + TILE - 14].mean(1) for k, x in tiles]))
        bands = [(b % 2, t) for b, (t, _) in enumerate(BANDS)]
        side.append(weights([np.stack([c[k, t // 2 + 1, cols + j] for j in NEAR]) for k, t in bands], [cap[k][t + 3:t + 5, 2 * cols + odd].mean(0) for k, t in bands]))
    place = lambda w: 2 * (np.array(w) / np.sum(w, 1, keepdims=True) * NEAR).sum(1) - (0, 1); return -np.mean(place(up) + .5), -np.mean(place(side))


def lab(y, c):
    y = (y - 64) / 876; u, v = c / 896; r, b = y + 1.5748 * v, y + 1.8556 * u; g = (y - .2126 * r - .0722 * b) / .7152; e = np.clip(np.stack([r, g, b], -1), 0, 1) ** 2.4
    x = e @ np.array([[.4124564, .3575761, .1804375], [.2126729, .7151522, .0721750], [.0193339, .1191920, .9503041]]).T / [.95047, 1, 1.08883]
    f = np.where(x > 216 / 24389, np.cbrt(x), (24389 / 27 * x + 16) / 116); return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def delta_e(p, q):
    """CIEDE2000"""
    (l1, a1, b1), (l2, a2, b2) = (np.moveaxis(np.asarray(x, float), -1, 0) for x in (p, q)); c = (np.hypot(a1, b1) + np.hypot(a2, b2)) / 2
    g = .5 * (1 - np.sqrt(c ** 7 / (c ** 7 + 25. ** 7))); a1, a2 = a1 * (1 + g), a2 * (1 + g); c1, c2 = np.hypot(a1, b1), np.hypot(a2, b2)
    h1, h2 = np.degrees(np.arctan2(b1, a1)) % 360, np.degrees(np.arctan2(b2, a2)) % 360; gray = c1 * c2 == 0; d = np.where(gray, 0, (h2 - h1 + 180) % 360 - 180)
    dl, dc, dh = l2 - l1, c2 - c1, 2 * np.sqrt(c1 * c2) * np.sin(np.radians(d / 2)); l, c = (l1 + l2) / 2, (c1 + c2) / 2; h = np.where(gray, h1 + h2, (h1 + d / 2) % 360); cos = lambda x: np.cos(np.radians(x))
    t = 1 - .17 * cos(h - 30) + .24 * cos(2 * h) + .32 * cos(3 * h + 6) - .2 * cos(4 * h - 63); sl = 1 + .015 * (l - 50) ** 2 / np.sqrt(20 + (l - 50) ** 2); sc, sh = 1 + .045 * c, 1 + .015 * c * t
    rt = -np.sin(np.radians(60 * np.exp(-((h - 275) / 25) ** 2))) * 2 * np.sqrt(c ** 7 / (c ** 7 + 25. ** 7)); return np.sqrt(np.maximum((dl / sl) ** 2 + (dc / sc) ** 2 + (dh / sh) ** 2 + rt * dc / sc * dh / sh, 0))


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    ry, rc = decoded(sys.argv[1]); inside = (slice(2, L - 2), slice(2, W - 2)); a = GRAIN["color grain"][0]
    areas = {"changing from line to line": (slice(*UPDOWN), slice(8, EDGE - 8)), "changing sideways": (slice(BANDS[0][0], BANDS[-1][1]), slice(8, EDGE - 8)), "moving grain": (slice(4, L - 4), slice(a + 8, W - 8))}
    say = lambda v, unit, plus, minus: "right" if abs(v) < .06 else f"{abs(v):.2f} {unit} too {plus if v > 0 else minus}"
    for path in sys.argv[2:]:
        y, c = capture(path, ry, rc); line = pictures(y, ry); want_y = ry[line, np.arange(L)].astype(float); own = np.stack([rc[line[::2], k, np.arange(L // 2)] for k in (0, 1)]) - 512.; want = every_pixel(own)
        d, e = np.abs(y - want_y), np.abs(c - want)[(slice(None), *inside)]; low, right = position(c, own); de = delta_e(lab(want_y, want), lab(y, c)); n = sorted(set(line.tolist()))
        print(f"\n{os.path.basename(path)} (picture {', '.join(str(i + 1) for i in n)} of {FRAMES})")
        print(f"  brightness: {(d == 0).mean() * 100:.3f} % of the pixels are the decoded value, largest difference {d.max():.0f} of 1,023")
        print(f"  color:      {(e <= .75).mean() * 100:.2f} % of the pixels are right within rounding, average difference {e.mean():.2f}, largest {e.max():.0f}")
        print(f"  color position: up-down {say(low, 'line', 'low', 'high')}, sideways {say(right, 'pixel', 'far right', 'far left')}")
        print("  average delta E of color " + ", ".join(f"{name} {de[s].mean():.2f}" for name, s in areas.items()))


if __name__ == "__main__":
    main()
