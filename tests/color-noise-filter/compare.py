"""Compares captures of the 4K HDR10 test video with what ffmpeg decodes from the same file: how much of the color grain is left?

usage: python3 compare.py videos/hdr10.mkv CAPTURE.bin[.gz]...       (captures from ../dv-black/capture.sh NAME hdr10, at a 2160p output)

The top 248 lines of the video are a measuring strip. Its right edge has grain in color only, different in every picture. Color is
stored at half size: one sample for four pixels. The video says it belongs to the upper left one, so that pixel has to show exactly
the decoded sample. Only those pixels are compared.
"""
import os, subprocess, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, "..", "dv-black"))
import decode as D

W, L, FRAMES = 3840, 248, 48                              # the video repeats after 48 pictures, videos/hdr10.mkv has 12 of them
DETAIL, EDGE = (0, 72), 2880                              # fine detail without color
GRAIN, COLOR_GRAIN = (EDGE + 8, EDGE + 472), (3600, 3824)  # grain in brightness, and in color
PATCH_TOP, PATCH_H, PATCH_W = 208, 32, 48                 # flat patches, to find the byte order of a capture


def decoded(video):
    """brightness (pictures, 248, 3840) and color (pictures, 2, 124, 1920) of the strip"""
    run = subprocess.run([os.environ.get("FFMPEG", "ffmpeg"), "-v", "error", "-nostdin", "-i", video, "-frames:v", str(FRAMES), "-vf", f"crop={W}:{L}:0:0", "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "-"], stdout=subprocess.PIPE, check=True)
    a = np.frombuffer(run.stdout, "<u2").reshape(-1, L * W * 3 // 2); return a[:, :L * W].reshape(-1, L, W), a[:, L * W:].reshape(-1, 2, L // 2, W // 2)


def capture(path, ry, rc):
    """brightness and color. The flat patches give the byte order, the fine detail the order of neighboring pixels."""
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
            best = sure, y, np.stack([f[perm[k]] ^ sign for k in (1, 2)])
    return best[1:]


def pictures(y, ry):
    """the picture every line comes from, found by the grain: a capture can fall between two of them"""
    e = np.stack([((y - r)[:, slice(*GRAIN)] ** 2).sum(1) for r in ry]); u, v = e[:, :31].sum(1).argmin(), e[:, -31:].sum(1).argmin()
    cut = min(range(1, L), key=lambda k: e[u, :k].sum() + e[v, k:].sum()); return np.where(np.arange(L) < cut, u, v)


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    ry, rc = decoded(sys.argv[1])
    for path in sys.argv[2:]:
        y, c = capture(path, ry, rc); line = pictures(y, ry); rows = np.arange(4, L // 2 - 4); cols = np.arange(COLOR_GRAIN[0] // 2, COLOR_GRAIN[1] // 2)
        own = np.stack([rc[line[2 * rows], k, rows] for k in (0, 1)])[:, :, cols].astype(float); seen = c[:, 2 * rows][:, :, 2 * cols].astype(float); off = np.abs(seen - own)
        middle = lambda a: a - a.mean((1, 2), keepdims=True); kept = (middle(seen) * middle(own)).sum() / (middle(own) ** 2).sum()
        if (y[:, slice(*GRAIN)] != ry[line, np.arange(L)][:, slice(*GRAIN)]).mean() > .5:
            print(f"\n{os.path.basename(path)}: none of the {len(ry)} pictures in this video. Capture again, or compare with a longer one"); continue
        print(f"\n{os.path.basename(path)} (picture {', '.join(str(i + 1) for i in sorted(set(line.tolist())))} of {len(ry)})")
        print(f"  brightness: {(y == ry[line, np.arange(L)]).mean() * 100:.3f} % of the pixels are the decoded value")
        print(f"  color grain: {(off <= 1).mean() * 100:.1f} % of the samples are right within rounding, average difference {off.mean():.2f} of 1,023 steps, largest {off.max():.0f}")
        print(f"  strength of the color grain: {kept * 100:.0f} %")


if __name__ == "__main__":
    main()
