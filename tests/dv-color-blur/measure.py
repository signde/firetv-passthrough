"""Reads from captures how much of its neighbors is mixed into each color sample that Dolby Vision sends over HDMI.

usage: python3 measure.py videos/dv-p81.mkv CAPTURE...      (.bin, .bin.gz or a .tar.xz with several; from ../dv-black/capture.sh NAME dv)

Dolby Vision goes out with one P and one T value for every two pixels. Each should be made from its own color column of the file.
The strip at the top of the video holds random color columns, so the share of every column can be solved for (least squares).
A capture whose colors were changed on purpose (see bits.sh) is read with the byte layout of the last one before it that was usual.
"""
import io, os, subprocess, sys, tarfile
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, "..", "dv-black"))
import decode as D

W, L, FRAMES = 3840, 248, 12
DETAIL, EDGE = (4, 12), 2880                              # fine detail without color; to the right of EDGE is moving grain
GRAIN = slice(EDGE + 8, EDGE + 472)
UPDOWN, TILE = (72, 140), 96                              # color that changes from line to line: Cb and Cr in turn, one sequence per tile
BANDS = [(140 + 16 * k, 156 + 16 * k) for k in range(4)]  # color that changes from column to column: Cb, Cr, Cb, Cr
GRAY = 500                                                # brightness under the color patterns
PATCH_TOP, PATCH_H, PATCH_W = 208, 32, 48                 # flat patches, to find the byte order of a capture
NEAR = np.arange(-4, 5)                                   # color samples around the own one


def decoded(video):
    """brightness (12, 248, 3840) and color (12, 2, 124, 1920) of the strip, as ffmpeg decodes it"""
    run = subprocess.run([os.environ.get("FFMPEG", "ffmpeg"), "-v", "error", "-nostdin", "-i", video, "-frames:v", str(FRAMES), "-vf", f"crop={W}:{L}:0:0", "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "-"], stdout=subprocess.PIPE, check=True)
    a = np.frombuffer(run.stdout, "<u2").reshape(FRAMES, -1); return a[:, :L * W].reshape(FRAMES, L, W), a[:, L * W:].reshape(FRAMES, 2, L // 2, W // 2)


def unpack(raw, found):
    """I for every pixel, and P and T (1920 columns each), in steps of 4096"""
    order, perm, flip, pt = found; px = (D.reorder(raw, D.ORDERS[order])[:, :W * 3].reshape(L, W, 3) ^ np.array(flip, np.uint8)).astype(int)
    n = [px[:, :, k // 2] >> (4 if k % 2 == 0 else 0) & 15 for k in range(6)]; i, c = (n[perm[k]] * 256 + n[perm[k + 1]] * 16 + n[perm[k + 2]] for k in (0, 3))
    return i, c[:, pt::2] - 2048., c[:, 1 - pt::2] - 2048.


def layout(raw, ry, rc):
    """the byte layout, or None when the flat patches don't have their colors. Patches can't tell the order of neighboring pixels, the fine detail can."""
    box = [(PATCH_TOP + 8, PATCH_TOP + PATCH_H - 8, i * PATCH_W + 8, (i + 1) * PATCH_W - 8) for i in range(EDGE // PATCH_W)]
    mid = lambda a, k, i: np.median(a[(PATCH_TOP + 8) // k:(PATCH_TOP + PATCH_H - 8) // k, (i * PATCH_W + 8) // k:((i + 1) * PATCH_W - 8) // k])
    _, found = D.dv(raw, box, np.array([[mid(ry[0], 1, i), mid(rc[0, 0], 2, i), mid(rc[0, 1], 2, i)] for i in range(len(box))], float)); best = None
    for f in found:
        if f[0] > 12 or f[0] > found[0][0] + .01:
            break
        one = f[1], f[2], f[7], f[8]; sure = np.corrcoef(unpack(raw, one)[0][slice(*DETAIL), :EDGE].ravel(), ry[0][slice(*DETAIL), :EDGE].ravel())[0, 1]
        if best is None or sure > best[0]:
            best = sure, one
    return best and best[1]


def solve(samples, seen):
    """the weights of the nine nearest color samples, and the share of the pattern they don't explain"""
    a = np.column_stack([*np.concatenate(samples, 1), np.ones(sum(map(len, seen)))]); b = np.concatenate(seen); w = np.linalg.lstsq(a, b, rcond=None)[0]
    return w[:-1], np.std(b - a @ w) / max(np.std(b), 1e-9)


def codes(k, seen):
    """P or T in steps of the file's Cb (k = 0, read from T) or Cr (k = 1, read from P), while the other color is neutral"""
    v = np.arange(-120, 121); x = D.expected_dv(np.stack([np.full(241, GRAY), 512 + v * (k == 0), 512 + v * (k == 1)], -1).astype(float))[:, 2 - k] - 2048
    return np.interp(seen, x, v) if x[-1] > x[0] else np.interp(seen, x[::-1], v[::-1])


def sideways(seen, c, band):
    """samples and measured values of one band of color columns"""
    top = BANDS[band][0]; n = np.arange(8, EDGE // 2 - 8); return np.stack([c[band % 2, top // 2 + 4, n + j] - 512. for j in NEAR]), seen[top + 6:top + 10, n].mean(0)


def updown(p, t, c, odd):
    rows = np.arange(UPDOWN[0] // 2 + 5, UPDOWN[1] // 2 - 5); xs, ys = [], []
    for i in range(EDGE // TILE):
        x = i * TILE // 2; xs.append(np.stack([c[i % 2, rows + j, x + TILE // 4] - 512. for j in NEAR])); ys.append(codes(i % 2, (t, p)[i % 2][2 * rows + odd, x + 8:x + TILE // 2 - 8].mean(1)))
    return solve(xs, ys)[0]


def picture(i, ry):
    """the picture of the twelve, by its grain; None when the grain isn't in the capture, or comes from another picture"""
    g = i[:, GRAIN] - i[:, GRAIN].mean(1, keepdims=True); r = ry[:, :, GRAIN] - ry[:, :, GRAIN].mean(2, keepdims=True)
    like = (r * g).sum((1, 2)) / np.sqrt((r ** 2).sum((1, 2)) * max((g ** 2).sum(), 1e-9)); return int(like.argmax()) if like.max() > .8 else None


def read(raw, ry, rc, last):
    """{what was read: (sideways weights, up-down weights or None)}, the picture, the layout"""
    own = layout(raw, ry, rc); i, p, t = unpack(raw, own or last); n = picture(i, ry)
    c = rc[-1 if n is None else n]  # outside the grain all pictures but the first are as good as the same
    if own:
        x, y = zip(*(sideways(codes(b % 2, (t, p)[b % 2]), c, b) for b in range(4)))
        return {"Cb and Cr": (solve(x, y)[0], [updown(p, t, c, odd) for odd in (0, 1)])}, n, own
    got = {}
    for name, seen in (("P", p), ("T", t)):
        for k, color in enumerate(("Cb", "Cr")):
            x, y = zip(*(sideways(seen, c, b) for b in (k, k + 2))); w, left = solve(x, y)
            if left < .35:  # this color's columns are in this channel
                got[f"{name}, made from {color}"] = w / w.sum(), None
    return got, n, None


def captures(paths):
    for path in paths:
        if ".tar" in path:
            with tarfile.open(path) as tar:
                for m in tar:
                    if m.isfile():
                        yield os.path.basename(m.name), np.frombuffer(tar.extractfile(m).read(), np.uint8).reshape(L, -1)
        else:
            yield os.path.basename(path), D.read(path)


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    ry, rc = decoded(sys.argv[1]); last = None; line = lambda w: " ".join(f"{v + 0:+.3f}" for v in np.round(w, 3))
    print(f"{'color column':44}" + " ".join(f"{j:+6d}" for j in NEAR[1:-1]) + "   finest detail kept"); print(f"{'  should be':44}" + line(1. * (NEAR[1:-1] == 0)) + "   100 %")
    for name, raw in captures(sys.argv[2:]):
        if raw.size != L * W * 3:
            raise SystemExit(f"{name}: this is not a Dolby Vision capture of a 2160p output")
        got, n, own = read(raw, ry, rc, last) if last or layout(raw, ry, rc) else (None, None, None)
        if got is None:
            raise SystemExit(f"{name}: this is not the test video, or it left the Cube in another format")
        last = own or last; name = name.split(".bin")[0]; print(name + ("" if n is None else f" (picture {n + 1} of {FRAMES})") + ("" if own else ": colors changed" + ("" if got else ", no pattern found")))
        for what, (w, lines) in got.items():
            print(f"{'  ' + what:44}{line(w[1:-1])}   {abs((w * (-1.) ** NEAR).sum() / w.sum()) * 100:3.0f} %")
            if lines:
                print("  up-down: a line with its own color " + line(lines[0][3:6]) + ", a line between two " + line(lines[1][3:6]))


if __name__ == "__main__":
    main()
