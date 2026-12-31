"""The measuring strip at the top of the 1080p test videos, and what ffmpeg decodes from them. Used by the other scripts here.

1920x1080 SDR BT.709 4:2:0, 23.976 fps, progressive. All numbers are 10-bit codes; the 8-bit videos hold them divided by 4.
"""
import os, subprocess
import numpy as np

W, H, L = 1920, 1080, 124                   # the strip is the top 124 lines
FRAMES, FPS = 48, "24000/1001"              # two seconds, then the video repeats
BLOCK, DETAIL = 80, (0, 40)                 # fine detail, 18 blocks without color
UPDOWN, TILE = (40, 76), 48                 # color that changes from line to line: Cb and Cr in turn, one sequence per tile
BANDS = [(76 + 8 * k, 84 + 8 * k) for k in range(4)]  # color that changes from column to column: Cb, Cr, Cb, Cr
PATCH_TOP, PATCH_H, PATCH_W = 108, 16, 24   # 60 flat patches, to find the byte order of a capture
EDGE = 1440                                 # right of this: grain that moves in every picture, over all lines of the strip
GRAIN = {"fine grain": (EDGE, EDGE + 240), "coarse grain": (EDGE + 240, EDGE + 360), "color grain": (EDGE + 360, W)}
FLAT, AMP = 500, 64                         # brightness under the color patterns, and their height


def blur(a, sigma):
    """Gaussian blur, 4 sigma wide, mirrored at the edges"""
    a = np.asarray(a); out = a.astype(float)
    for axis, s in enumerate(np.broadcast_to(sigma, (a.ndim,))):
        if s <= 0:
            continue
        r = int(4 * s + .5); k = np.exp(-.5 * (np.arange(-r, r + 1) / s) ** 2); k /= k.sum(); n = a.shape[axis]
        i = np.arange(-r, n + r) % (2 * n); i = np.where(i < n, i, 2 * n - 1 - i); p = np.take(out, i, axis)
        out = sum(w * np.take(p, np.arange(n) + j, axis) for j, w in enumerate(k))
    return out


def patches():
    """[(Y, Cb, Cr)]"""
    d = [(24, 0), (-24, 0), (0, 24), (0, -24), (16, 16), (-16, -16), (20, -12)]
    return [(int(round(v)), 512, 512) for v in np.linspace(64, 940, 24)] + [(y, 512 + u, 512 + v) for y in (120, 180, 300, 400, 600) for u, v in d] + [(700, 512, 512)]


def detail():
    """{name: 40 x 80 block of brightness}"""
    y, x = np.mgrid[0:40, 0:BLOCK]; r = np.random.default_rng(1); s = lambda m, a=300, b=600: np.where(m, b, a)
    square = 500 + r.choice([-18, -10, 10, 18], (6, 11)); rings = ((x - 40) ** 2 + (y - 20) ** 2) / 80
    return {"stripes, 1 pixel, upright": s(x % 2), "stripes, 1 pixel, flat": s(y % 2), "checkerboard": s((x + y) % 2),
            "stripes, 2 pixels, upright": s(x // 2 % 2), "stripes, 2 pixels, flat": s(y // 2 % 2),
            "faint stripes, 1 pixel, upright": s(x % 2, 484, 516), "faint stripes, 1 pixel, flat": s(y % 2, 484, 516),
            "single lines, upright": s(x % 16 == 8), "single lines, flat": s(y % 12 == 6), "slanted lines": s((x + 3 * y) % 16 < 2),
            "rings": np.round(450 + 150 * np.cos(np.pi * rings)).astype(int),
            "strong texture": 450 + 100 * (2 * r.integers(0, 2, (40, BLOCK)) - 1), "faint texture": 450 + 13 * (2 * r.integers(0, 2, (40, BLOCK)) - 1),
            "soft texture": np.clip(np.round(450 + 90 * blur(r.normal(size=(40, BLOCK)), 1) / .28), 200, 800).astype(int),
            "dark texture": 90 + 10 * r.integers(0, 3, (40, BLOCK)), "slow ramp": 400 + x // 4,
            "blocks on the 8-pixel grid": square[y // 8, x // 8], "the same, 4 pixels off the grid": square[(y + 4) // 8, (x + 4) // 8]}


def strip():
    """the unmoving part: brightness (124, 1920) and color (2, 62, 960)"""
    y = np.full((L, W), 64, np.uint16); c = np.full((2, L // 2, W // 2), 512, np.uint16); r = np.random.default_rng(2)
    for i, b in enumerate(detail().values()):
        y[DETAIL[0]:DETAIL[1], i * BLOCK:(i + 1) * BLOCK] = b
    y[UPDOWN[0]:BANDS[-1][1], :EDGE] = FLAT; sign = lambda *n: AMP * (2 * r.integers(0, 2, n) - 1)
    for t in range(EDGE // TILE):
        c[t % 2, UPDOWN[0] // 2:UPDOWN[1] // 2, t * TILE // 2:(t + 1) * TILE // 2] = 512 + sign((UPDOWN[1] - UPDOWN[0]) // 2, 1)
    for k, (t, b) in enumerate(BANDS):
        c[k % 2, t // 2:b // 2, :EDGE // 2] = 512 + sign(1, EDGE // 2)
    for i, (l, u, v) in enumerate(patches()):
        y[PATCH_TOP:PATCH_TOP + PATCH_H, i * PATCH_W:(i + 1) * PATCH_W] = l
        a = (slice(PATCH_TOP // 2, (PATCH_TOP + PATCH_H) // 2), slice(i * PATCH_W // 2, (i + 1) * PATCH_W // 2)); c[0][a] = u; c[1][a] = v
    y[:, EDGE:GRAIN["color grain"][0]] = 450; y[:, GRAIN["color grain"][0]:] = FLAT
    return y, c


def decoded(video):
    """what ffmpeg decodes: brightness (48, 124, 1920) and color (48, 2, 62, 960)"""
    run = subprocess.run([os.environ.get("FFMPEG", "ffmpeg"), "-v", "error", "-nostdin", "-i", video, "-frames:v", str(FRAMES), "-vf", f"crop={W}:{L}:0:0", "-f", "rawvideo", "-"], stdout=subprocess.PIPE, check=True)
    a = np.frombuffer(run.stdout, np.uint8); a = a.astype(np.uint16) << 2 if a.size == FRAMES * W * L * 3 // 2 else a.view("<u2")
    a = a.reshape(FRAMES, -1); return a[:, :L * W].reshape(FRAMES, L, W), a[:, L * W:].reshape(FRAMES, 2, L // 2, W // 2)
