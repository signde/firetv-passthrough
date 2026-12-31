"""Compares captures of the 4K HDR10 test video with what ffmpeg decodes from the same file: where is the color?

usage: python3 compare.py videos/hdr10.mkv CAPTURE.bin[.gz]...       (captures from ../dv-black/capture.sh NAME hdr10, at a 2160p output)

The top 248 lines of the video are a measuring strip. Color is stored at half size, and a box fills in the pixels between. The
video says its color belongs to the upper left one of four pixels. "Right" is the straight line between the decoded samples, with
the samples in that place.
"""
import os, subprocess, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, "..", "dv-black"))
import decode as D

W, L, FRAMES = 3840, 248, 12
DETAIL, EDGE = (0, 72), 2880                              # fine detail without color
GRAIN = (EDGE + 8, EDGE + 472)                            # grain that differs in every picture
UPDOWN, TILE = (72, 140), 96                              # color that changes from line to line: Cb and Cr in turn, one sequence per tile
BANDS = [(140 + 16 * k, 156 + 16 * k) for k in range(4)]  # color that changes from column to column: Cb, Cr, Cb, Cr
PATCH_TOP, PATCH_H, PATCH_W = 208, 32, 48                 # flat patches, to find the byte order of a capture
NEAR = np.arange(-4, 5)                                   # color samples around the one that belongs to a pixel


def decoded(video):
    """brightness (12, 248, 3840) and color (12, 2, 124, 1920) of the strip"""
    run = subprocess.run([os.environ.get("FFMPEG", "ffmpeg"), "-v", "error", "-nostdin", "-i", video, "-frames:v", str(FRAMES), "-vf", f"crop={W}:{L}:0:0", "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "-"], stdout=subprocess.PIPE, check=True)
    a = np.frombuffer(run.stdout, "<u2").reshape(FRAMES, -1); return a[:, :L * W].reshape(FRAMES, L, W), a[:, L * W:].reshape(FRAMES, 2, L // 2, W // 2)


def capture(path, ry, rc):
    """brightness and color (from -512 to 511). The flat patches give the byte order, the fine detail the order of neighboring pixels."""
    raw = D.read(path)
    if raw.size != D.LINES * W * 4:
        raise SystemExit(f"{path}: this is not an HDR10 capture of a 2160p output")
    box = [(PATCH_TOP + 8, PATCH_TOP + PATCH_H - 8, i * PATCH_W + 8, (i + 1) * PATCH_W - 8) for i in range(EDGE // PATCH_W)]
    mid = lambda a, k, i: np.median(a[(PATCH_TOP + 8) // k:(PATCH_TOP + PATCH_H - 8) // k, (i * PATCH_W + 8) // k:((i + 1) * PATCH_W - 8) // k])
    _, found = D.ten_bit(raw, box, np.array([[mid(ry[0], 1, i), mid(rc[0, 0], 2, i), mid(rc[0, 1], 2, i)] for i in range(len(box))], float))
    if not found or found[0][0] > 12:
        raise SystemExit(f"{path}: this is not the test video, or it left the Cube as SDR or Dolby Vision")
    best = None
    for error, _, perm, _, _, _, _, order, end, low, sign in found:
        if error > found[0][0] + .01:
            break
        b = D.reorder(raw, D.ORDERS[order]).reshape(L, W, 4).astype(np.int64) @ (1 << np.array([24, 16, 8, 0] if end == "big" else [0, 8, 16, 24]))
        f = [b >> (low + 10 * k) & 1023 for k in range(3)]; y = f[perm[0]].astype(float); sure = np.corrcoef(y[slice(*DETAIL), :EDGE].ravel(), ry[0][slice(*DETAIL), :EDGE].ravel())[0, 1]
        if best is None or sure > best[0]:
            best = sure, y, np.stack([(f[perm[k]] ^ sign) - 512. for k in (1, 2)])
    return best[1:]


def pictures(y, ry):
    """the picture every line comes from, found by the grain: a capture can fall between two of them"""
    e = np.stack([((y - r)[:, slice(*GRAIN)] ** 2).sum(1) for r in ry]); u, v = e[:, :31].sum(1).argmin(), e[:, -31:].sum(1).argmin()
    cut = min(range(1, L), key=lambda k: e[u, :k].sum() + e[v, k:].sum()); return np.where(np.arange(L) < cut, u, v)


def weights(samples, seen):
    a = np.column_stack([*np.concatenate(samples, 1), np.ones(sum(map(len, seen)))]); return np.linalg.lstsq(a, np.concatenate(seen), rcond=None)[0][:-1]


def position(cap, c):
    """(lines too low, pixels too far right), and how much each color sample counts for the left and the right one of its two pixels"""
    up, side = [], []; rows = np.arange(UPDOWN[0] // 2 + 5, UPDOWN[1] // 2 - 5); cols = np.arange(8, EDGE // 2 - 8)
    for odd in (0, 1):
        tiles = [(t % 2, t * TILE) for t in range(EDGE // TILE)]
        up.append(weights([np.stack([c[k, rows + j, (x + TILE // 2) // 2] for j in NEAR]) for k, x in tiles], [cap[k][2 * rows + odd, x + 16:x + TILE - 16].mean(1) for k, x in tiles]))
        bands = [(b % 2, t) for b, (t, _) in enumerate(BANDS)]
        side.append(weights([np.stack([c[k, t // 2 + 4, cols + j] for j in NEAR]) for k, t in bands], [cap[k][t + 6:t + 10, 2 * cols + odd].mean(0) for k, t in bands]))
    place = lambda w: 2 * (np.array(w) / np.sum(w, 1, keepdims=True) * NEAR).sum(1) - (0, 1); return -np.mean(place(up)), -np.mean(place(side)), side


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    ry, rc = decoded(sys.argv[1]); say = lambda v, unit, plus, minus: "right" if abs(v) < .06 else f"{abs(v):.2f} {unit} too {plus if v > 0 else minus}"
    for path in sys.argv[2:]:
        y, c = capture(path, ry, rc); line = pictures(y, ry); own = np.stack([rc[line[::2], k, np.arange(L // 2)] for k in (0, 1)]) - 512.; low, right, side = position(c, own)
        print(f"\n{os.path.basename(path)} (picture {', '.join(str(i + 1) for i in sorted(set(line.tolist())))} of {FRAMES})")
        print(f"  brightness: {(y == ry[line, np.arange(L)]).mean() * 100:.3f} % of the pixels are the decoded value")
        print(f"  color position: up-down {say(low, 'line', 'low', 'high')}, sideways {say(right, 'pixel', 'far right', 'far left')}")
        for name, w in zip(("left", "right"), side):
            print(f"  {name + ' pixel:':13} {round(w[4], 2) + 0:.2f} of its own color sample, {round(w[5], 2) + 0:.2f} of the next one to the right")


if __name__ == "__main__":
    main()
