"""How much of the decoded picture an app gets that draws AV1 into its own window.

usage: python3 compare_window.py CLIP.ivf PICTURE OUT.rgba...       (OUT.rgba from Tex.java, PICTURE counted from 0)
"""
import os, struct, subprocess, sys
import numpy as np


def fine(a):
    """each pixel against its four neighbors: the finest detail"""
    return a[1:-1, 1:-1] - (a[1:-1, :-2] + a[1:-1, 2:] + a[:-2, 1:-1] + a[2:, 1:-1]) / 4


def main():
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    clip, n = sys.argv[1], int(sys.argv[2]); w, h = struct.unpack("<HH", open(clip, "rb").read(16)[12:])
    run = subprocess.run([os.environ.get("FFMPEG", "ffmpeg"), "-v", "error", "-nostdin", "-i", clip, "-vf", f"select=eq(n\\,{n})", "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "-"], stdout=subprocess.PIPE, check=True)
    ref = (np.frombuffer(run.stdout, "<u2")[:w * h].reshape(h, w).astype(float) - 64) / 876 * 255; inside = (ref > 2) & (ref < 253)
    for path in sys.argv[3:]:
        y = np.fromfile(path, np.uint8).reshape(h, w, 4)[..., :3] @ [.2126, .7152, .0722]
        y = max((y, y[::-1]), key=lambda a: np.corrcoef(a[::3, ::3].ravel(), ref[::3, ::3].ravel())[0, 1])  # OpenGL can give it upside down
        f, g = fine(ref), fine(y); print(f"{os.path.basename(path)}: finest detail kept {(f * g).sum() / (f * f).sum() * 100:.0f} %, average difference {np.abs(y - ref)[inside].mean():.2f} of 255")


if __name__ == "__main__":
    main()
