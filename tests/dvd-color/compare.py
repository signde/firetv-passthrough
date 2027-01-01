"""Compares captures of the DVD test videos with what ffmpeg decodes from the same file: was the color converted for HD?

usage: python3 compare.py VIDEO.mkv CAPTURE.bin[.gz]...

The captures come from ../dv-black/capture.sh NAME sdr, at a 1080p or 2160p output. The first 22 lines of the video hold 24
flat patches: 8 greys and 16 colors. DVDs store color with the BT.601 formula. An HD signal is read with the one of BT.709.
"Right" is the same color in BT.709. Delta E is dE2000 for an HD display with gamma 2.4, against a DVD player that also converts
the slightly different red, green and blue of the DVD system. A matrix can't do that, so some of it stays.
"""
import os, re, subprocess, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, "..", "dv-black"))
import decode as D

W, PATCH, PATCHES, LINES = 720, 30, 24, 22                # the file: 24 patches of 30 x 22 pixels
XYZ = lambda p: (lambda m: m * (np.linalg.inv(m) @ np.array([.3127 / .3290, 1, (1 - .3127 - .3290) / .3290])))(np.array([[x / y, 1, (1 - x - y) / y] for x, y in p]).T)
HD = XYZ([(.64, .33), (.30, .60), (.15, .06)])
SYSTEM = {480: XYZ([(.63, .34), (.31, .595), (.155, .07)]), 576: XYZ([(.64, .33), (.29, .60), (.15, .06)])}


def decoded(video):
    """10-bit values of the patches, and the height of the picture"""
    run = subprocess.run([os.environ.get("FFMPEG", "ffmpeg"), "-hide_banner", "-nostdin", "-i", video, "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "-"], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    size = run.returncode == 0 and re.search(rb"Video:.* 720x(480|576)[ ,]", run.stderr)
    if not size:
        raise SystemExit(f"{video}: ffmpeg gives no 720x480 or 720x576 picture for this file")
    h = int(size[1]); a = np.frombuffer(run.stdout, "<u2"); y = a[:W * h].reshape(h, W); c = a[W * h:].reshape(2, h // 2, W // 2)
    return np.array([[np.median(y[3:LINES - 3, x + 4:x + PATCH - 4]), *(np.median(p[2:LINES // 2 - 2, x // 2 + 3:(x + PATCH) // 2 - 3]) for p in c)] for x in range(0, W, PATCH)]), h


def convert(p, system=None):
    """BT.601 values -> BT.709; with system also from its red, green and blue to those of HD"""
    y, u, v = (p[:, 0] - 64) / 876, (p[:, 1] - 512) / 896, (p[:, 2] - 512) / 896; r, b = y + 1.402 * v, y + 1.772 * u; c = np.stack([r, (y - .299 * r - .114 * b) / .587, b], 1)
    if system is not None:
        c = np.clip(np.clip(c, 0, 1) ** 2.4 @ (np.linalg.inv(HD) @ system).T, 0, 1) ** (1 / 2.4)
    y = c @ [.2126, .7152, .0722]; return np.stack([64 + 876 * y, 512 + 896 * (c[:, 2] - y) / 1.8556, 512 + 896 * (c[:, 0] - y) / 1.5748], 1)


def lab(p):
    y, u, v = (p[:, 0] - 64) / 876, (p[:, 1] - 512) / 896, (p[:, 2] - 512) / 896; r, b = y + 1.5748 * v, y + 1.8556 * u
    x = np.clip(np.stack([r, (y - .2126 * r - .0722 * b) / .7152, b], 1), 0, 1) ** 2.4 @ HD.T / [.3127 / .3290, 1, (1 - .3127 - .3290) / .3290]
    f = np.where(x > 216 / 24389, np.cbrt(x), (24389 / 27 * x + 16) / 116); return np.stack([116 * f[:, 1] - 16, 500 * (f[:, 0] - f[:, 1]), 200 * (f[:, 1] - f[:, 2])], 1)


def delta_e(p, q):
    (l1, a1, b1), (l2, a2, b2) = lab(p).T, lab(q).T; c = (np.hypot(a1, b1) + np.hypot(a2, b2)) / 2; g = 1.5 - .5 * np.sqrt(c ** 7 / (c ** 7 + 25 ** 7)); a1, a2 = g * a1, g * a2
    c1, c2 = np.hypot(a1, b1), np.hypot(a2, b2); h1, h2 = np.degrees(np.arctan2(b1, a1)) % 360, np.degrees(np.arctan2(b2, a2)) % 360; none = c1 * c2 == 0; turn = np.where(none, 0, (h2 - h1 + 180) % 360 - 180)
    l, c, dh = (l1 + l2) / 2, (c1 + c2) / 2, 2 * np.sqrt(c1 * c2) * np.sin(np.radians(turn) / 2); h = np.where(none, h1 + h2, (h1 + turn / 2) % 360); cos = lambda k, s: np.cos(np.radians(k * h + s))
    t = 1 - .17 * cos(1, -30) + .24 * cos(2, 0) + .32 * cos(3, 6) - .2 * cos(4, -63); sl, sc, sh = 1 + .015 * (l - 50) ** 2 / np.sqrt(20 + (l - 50) ** 2), 1 + .045 * c, 1 + .015 * c * t
    rt = -2 * np.sqrt(c ** 7 / (c ** 7 + 25 ** 7)) * np.sin(np.radians(60 * np.exp(-((h - 275) / 25) ** 2))); x, y, z = (l2 - l1) / sl, (c2 - c1) / sc, dh / sh; return np.sqrt(np.maximum(x * x + y * y + z * z + rt * y * z, 0))


def capture(path, h, ways):
    """the patches of a capture, 10 bits. The byte order is the one that comes closest to one of the ways."""
    D.WIDTH = 1920; raw = D.read(path); D.WIDTH = raw.shape[1] // 4
    if D.WIDTH not in (1920, 3840):
        raise SystemExit(f"{path}: this is not an SDR capture of a 1080p or 2160p output")
    high, wide = D.WIDTH * 9 / 16 / h, D.WIDTH / W; box = [(int(5 * high), int((LINES - 5) * high), int((x + 6) * wide), int((x + PATCH - 6) * wide)) for x in range(0, W, PATCH)]
    best = min((D.ten_bit(raw, box, w)[1][0] for w in ways), key=lambda f: f[0])
    if best[0] > 8:
        raise SystemExit(f"{path}: this is not the test video, or it left the Cube as HDR10 or Dolby Vision")
    return best[4]


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    file, h = decoded(sys.argv[1]); right = convert(file); player = convert(file, SYSTEM[h])
    for path in sys.argv[2:]:
        got = capture(path, h, (file, right)); off, same = np.abs(got - right).max(), np.abs(got - file).max(); e = delta_e(player, got)
        print(f"\n{os.path.basename(path)} ({D.WIDTH * 9 // 16}p output)")
        print("  " + ("converted to BT.709" if off < 3 else "not converted: the values of the DVD" if same < 3 else "neither the DVD's values nor BT.709") + f"; off from BT.709 by at most {off:.1f} of 1023")
        print(f"  Delta E: average {e.mean():.1f}, largest {e.max():.1f}")


if __name__ == "__main__":
    main()
