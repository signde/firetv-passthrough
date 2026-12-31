"""Makes the 1080p test videos: 1920x1080 SDR, 23.976 fps, progressive, 90 s, no sound.

usage: python3 make_videos.py OUT_DIR WORK_DIR [NAME]...       (all without a name: h264-8, h264-10, hevc-8, hevc-10, av1-8, av1-10, vp9-8, vp9-10, mpeg2)
       python3 make_videos.py repeat SHORT.mkv LONG.mkv       (the two seconds of videos/h264.mkv, 45 times)

Needs numpy, Pillow and ffmpeg with libx264, libx265, libaom and libvpx. ffmpeg is taken from PATH or from the variable FFMPEG,
the font of the text on the picture from FONT. The strip that compare.py reads is at the top. Below it is a grainy picture, so
that a filter that looks at the whole frame sees one, and patches that show the color position to the eye.
"""
import os, subprocess, sys
import numpy as np
from pattern import *

FFMPEG, FONT = os.environ.get("FFMPEG", "ffmpeg"), os.environ.get("FONT", "DejaVuSans.ttf")
TAGS = ["-color_range", "tv", "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709"]
X265 = f"crf=14:keyint={FRAMES}:min-keyint={FRAMES}:open-gop=0:bframes=0:scenecut=0:no-sao=1:deblock=-3,-3:psy-rd=0:psy-rdoq=0:aq-mode=1:aq-strength=0.4:level-idc=4.1:high-tier=1:vbv-maxrate=40000:vbv-bufsize=40000:repeat-headers=1:log-level=warning"
GOP = ["-g", str(FRAMES), "-keyint_min", str(FRAMES)]
AV1 = ["-c:v", "libaom-av1", "-cpu-used", "4", "-row-mt", "1", "-tiles", "2x2", "-threads", "8", "-crf", "18", "-b:v", "0", *GOP, "-lag-in-frames", "0", "-enable-cdef", "0", "-enable-restoration", "0", "-aq-mode", "0"]
X264 = ["-c:v", "libx264", "-level:v", "4.1", "-crf", "14", "-x264-params", f"keyint={FRAMES}:min-keyint={FRAMES}:scenecut=0:open-gop=0:bframes=0:deblock=-3,-3:psy=0:aq-mode=1:aq-strength=0.4:vbv-maxrate=40000:vbv-bufsize=30000:mbtree=0:8x8dct=1"]
VP9 = ["-c:v", "libvpx-vp9", "-deadline", "good", "-cpu-used", "4", "-row-mt", "1", "-tile-columns", "2", "-threads", "8", "-crf", "8", "-b:v", "0", *GOP, "-lag-in-frames", "0", "-auto-alt-ref", "0"]
CODECS = {
    "h264-8": ("yuv420p", [*X264, "-profile:v", "high"]),
    "h264-10": ("yuv420p10le", [*X264, "-profile:v", "high10"]),
    "hevc-8": ("yuv420p", ["-c:v", "libx265", "-preset", "fast", "-x265-params", X265]),
    "hevc-10": ("yuv420p10le", ["-c:v", "libx265", "-preset", "fast", "-x265-params", X265]),
    "av1-8": ("yuv420p", AV1),
    "av1-10": ("yuv420p10le", AV1),
    "mpeg2": ("yuv420p", ["-c:v", "mpeg2video", "-profile:v", "main", "-level:v", "high", "-q:v", "1", "-qmin", "1", "-dc", "10", "-g", "12", "-bf", "0", "-sc_threshold", "1000000000", "-maxrate", "80M", "-bufsize", "9781248"]),
    "vp9-8": ("yuv420p", VP9),
    "vp9-10": ("yuv420p10le", [*VP9, "-profile:v", "2"])}
TOP, BOTTOM = 220, 700  # the grainy picture


def still():
    """the whole picture without its grain"""
    from PIL import Image, ImageDraw, ImageFont
    y = np.full((H, W), 64.); c = np.full((2, H // 2, W // 2), 512.); r = np.random.default_rng(7); h, w = BOTTOM - TOP, W - 160
    clouds = blur(sum(a * s * blur(r.normal(size=(h // 4, w // 4)), s) for a, s in ((60, 3), (60, 9), (70, 30))).repeat(4, 0).repeat(4, 1), 2)
    y[TOP:BOTTOM, 80:80 + w] = np.clip(400 + clouds, 120, 700); c[:, TOP // 2:BOTTOM // 2, 40:40 + w // 2] += np.clip(blur(r.normal(size=(2, h // 2, w // 2)), (0, 60, 60)) * 2700, -90, 90)
    for i, (u, v) in enumerate(((-36, 88), (-48, -72), (100, -24), (-96, 12), (32, -88), (60, 72))):
        # The color and its opposite on alternate color lines. The bright lines are the upper (left half) or the lower one (right half) of the pair with the color.
        x = 80 + i * 296; sign = np.where(np.arange(60) % 2, -1, 1)[:, None]; a = (slice(410, 470), slice(x // 2, x // 2 + 140)); c[0][a] = 512 + sign * u; c[1][a] = 512 + sign * v
        y[820:940:4, x:x + 140] = 520; y[821:940:4, x + 140:x + 280] = 520
    im = Image.new("L", (W, H), 0); d = ImageDraw.Draw(im)
    for ty, size, text in ((150, 34, "1080p test: fine detail, moving grain and color position"), (775, 22, "When the color position is right, the left and the right half of each patch are equally colorful."),
                           (955, 22, "Color half a line too high: strong on the left, gray on the right. Too low: the other way round. View close up.")):
        d.text((80, ty), text, fill=255, font=ImageFont.truetype(FONT, size))
    m = np.asarray(im) / 255.; return np.where(m > 0, 64 + m * 560, y), c


def frames(eight):
    y0, c0 = still(); y0[:L], c0[:, :L // 2] = strip(); r = np.random.default_rng(11); w = W - 160; fine, coarse, color = (GRAIN[k] for k in GRAIN)
    grain = blur(r.normal(size=(H, W + 1200)), .6); grain *= 12 / grain.std(); places = r.permutation(20 * 30)[:FRAMES]
    for n in range(FRAMES):
        y, c = y0.copy(), c0.copy(); gy, gx = places[n] // 30 * 29, places[n] % 30 * 39 + n % 7; y[TOP:BOTTOM, 80:80 + w] += grain[gy:gy + BOTTOM - TOP, gx:gx + w]
        y[:L, slice(*fine)] += np.clip(12 * r.normal(size=(L, fine[1] - fine[0])), -50, 50)
        k = blur(r.normal(size=(L, coarse[1] - coarse[0])), 1); y[:L, slice(*coarse)] += np.clip(k * 14 / k.std(), -50, 50)
        k = blur(r.normal(size=(2, L // 2, (color[1] - color[0]) // 2)), (0, .6, .6)); c[:, :L // 2, color[0] // 2:] += np.clip(k * 18 / k.std(), -70, 70)
        a = np.round(np.concatenate([np.clip(y, 64, 940).ravel(), c.ravel()])).astype("<u2"); yield ((a + 2) >> 2).astype(np.uint8).tobytes() if eight else a.tobytes()


def repeat(short, long, times=45):
    subprocess.run([FFMPEG, "-v", "error", "-nostdin", "-y", "-stream_loop", str(times - 1), "-i", short, "-c", "copy", long], check=True)


def make(kind, out, work):
    fmt, codec = CODECS[kind]; short = os.path.join(work, kind + ".mkv")
    p = subprocess.Popen([FFMPEG, "-v", "warning", "-y", "-f", "rawvideo", "-pix_fmt", fmt, "-s", f"{W}x{H}", "-r", FPS, *TAGS, "-i", "-",
                          *([] if kind.startswith(("av1", "mpeg2", "vp9")) else ["-vf", f"addroi=0:0:{W}:128:-0.8,addroi=0:816:{W}:128:-0.5"]), *TAGS, *codec, short], stdin=subprocess.PIPE)
    for f in frames(fmt == "yuv420p"):
        p.stdin.write(f)
    p.stdin.close()
    if p.wait():
        raise SystemExit(f"{kind}: ffmpeg failed")
    long = os.path.join(out, kind + ".mkv"); repeat(short, long); sy, sc = strip(); y, c = decoded(long); e = EDGE
    print(f"{long}: {os.path.getsize(long) / 1e6:.0f} MB. The strip after encoding is off by {np.abs(y[:, :, :e].astype(int) - sy[:, :e]).mean():.2f} in brightness and {np.abs(c[..., :e // 2].astype(int) - sc[..., :e // 2]).mean():.2f} in color on average", flush=True)


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "repeat":
        repeat(*sys.argv[2:])
    elif len(sys.argv) < 3 or set(sys.argv[3:]) - set(CODECS):
        raise SystemExit(__doc__)
    else:
        for folder in sys.argv[1:3]:
            os.makedirs(folder, exist_ok=True)
        for name in sys.argv[3:] or CODECS:
            make(name, *sys.argv[1:3])
