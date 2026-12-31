"""Reads from captures of the film grain test how often the grain was added, and where the color is.

usage: python3 grain.py av1-10-grain.mkv CAPTURE.bin[.gz]...       (captures from ../dv-black/capture.sh NAME sdr, at a 1080p output)

The left part of the strip is the same in every picture, so what differs there from the picture without grain is the grain. When
the TV layer adds it, the Cube uses the grain that belongs to the picture before. That can't be seen, grain is random. When the
decoder has already added it, the TV layer's own grain comes on top as other noise.
"""
import os, subprocess, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [os.path.join(HERE, "..", d) for d in ("hd-deinterlacer", "dv-black")]
import compare as C
from pattern import *

D = C.D


def without_grain(video):
    """what ffmpeg decodes when it leaves the grain out: brightness and color of the strip"""
    run = subprocess.run([os.environ.get("FFMPEG", "ffmpeg"), "-v", "error", "-nostdin", "-export_side_data", "film_grain", "-i", video, "-frames:v", str(FRAMES), "-vf", f"crop={W}:{L}:0:0", "-f", "rawvideo", "-"], stdout=subprocess.PIPE, check=True)
    a = np.frombuffer(run.stdout, "<u2").reshape(FRAMES, -1); return a[:, :L * W].reshape(FRAMES, L, W).astype(int), a[:, L * W:].reshape(FRAMES, 2, L // 2, W // 2)


def capture(path, clean, color):
    """brightness and color of a capture. Grain blurs the flat patches, so every byte order that is near them is tried on the fine detail."""
    if len(raw := D.read(path)) != D.LINES or raw.size != D.LINES * W * 4:
        raise SystemExit(f"{path}: this is not a capture of a 1080p output")
    box = [(PATCH_TOP + 4, PATCH_TOP + PATCH_H - 4, i * PATCH_W + 4, (i + 1) * PATCH_W - 4) for i in range(EDGE // PATCH_W)]
    mid = lambda a, k, i: np.median(a[(PATCH_TOP + 4) // k:(PATCH_TOP + PATCH_H - 4) // k, (i * PATCH_W + 4) // k:((i + 1) * PATCH_W - 4) // k])
    _, found = D.ten_bit(raw, box, np.array([[mid(clean[0], 1, i), mid(color[0, 0], 2, i), mid(color[0, 1], 2, i)] for i in range(len(box))], float)); best = None
    for error, _, perm, _, _, _, _, order, end, low, sign in found:
        if error > found[0][0] + 15:
            break
        b = D.reorder(raw, D.ORDERS[order])[:L].reshape(L, W, 4).astype(np.int64) @ (1 << np.array([24, 16, 8, 0] if end == "big" else [0, 8, 16, 24]))
        f = [b >> (low + 10 * k) & 1023 for k in range(3)]; off = np.abs(f[perm[0]][slice(*DETAIL), :EDGE] - clean[0, slice(*DETAIL), :EDGE]).mean()
        if best is None or off < best[0]:
            best = off, f[perm[0]], np.stack([(f[perm[k]] ^ sign) - 512. for k in (1, 2)])
    if best is None or best[0] > 60:
        raise SystemExit(f"{path}: this is not the film grain test, or it left the Cube as HDR10 or Dolby Vision")
    return best[1:]


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    ry, _ = decoded(sys.argv[1]); clean, color = without_grain(sys.argv[1]); g = (ry.astype(int) - clean)[:, :, :EDGE]; flat = g.reshape(FRAMES, -1).astype(float)
    if not flat.any():
        raise SystemExit(f"{sys.argv[1]}: no separate film grain in this video")
    for path in sys.argv[2:]:
        y, c = capture(path, clean, color); seen = (y - clean[0])[:, :EDGE]; w, *_ = np.linalg.lstsq(flat.T, seen.ravel().astype(float), rcond=None)
        one = int(w.argmax()); exact = (y[:, :EDGE] == ry[one][:, :EDGE]).mean() * 100
        low, right = C.position(c, color[0] - 512.); say = lambda v, unit, plus, minus: "right" if abs(v) < .06 else f"{abs(v):.2f} {unit} too {plus if v > 0 else minus}"
        own = np.flatnonzero(np.abs(w) > .2); rest = seen.ravel() - w[own] @ flat[own]
        print(f"\n{os.path.basename(path)}\n  grain added: " + ", ".join(f"that of picture {i + 1} at {w[i] * 100:.0f} %" for i in own) + f"; other noise on top: {rest.std() / flat[one].std() * 100:.0f} % of its strength")
        print(f"  brightness: {exact:.1f} % of the pixels are the decoded value with the grain of picture {one + 1}")
        print(f"  color position: up-down {say(low, 'line', 'low', 'high')}, sideways {say(right, 'pixel', 'far right', 'far left')}")


if __name__ == "__main__":
    main()
