"""Makes the three test videos and patches.json: 4K files to measure what a box sends for black, greys and dark colours.

The same patches three times, 3840x2160 HEVC Main10 4:2:0: Dolby Vision profile 8.1 and HDR10 (PQ BT.2020), and SDR
(BT.709). The 120 patches lie in the top 240 lines, because a capture strip has to be small (see capture.sh); the rest of
the picture repeats the near-black steps larger, for the eye. patches.json lists the code values of every patch.

usage: python3 make_videos.py OUT_DIR WORK_DIR [dv|hdr10|sdr]
Needs numpy, Pillow, ffmpeg (with libx265), mkvmerge and, for dv, dovi_tool. They are taken from PATH, or from the variables
FFMPEG, MKVMERGE and DOVI_TOOL. FONT names the font file for the text on the picture. WORK_DIR takes a few GB for a while.
"""
import json, os, subprocess, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont

FFMPEG, MKVMERGE, DOVI_TOOL = (os.environ.get(k, k.lower()) for k in ("FFMPEG", "MKVMERGE", "DOVI_TOOL"))
FONT = os.environ.get("FONT", "DejaVuSans.ttf")
FPS, FRAMES = "24000/1001", 1438  # 60 s
W, H, PW, PH, TOPS = 3840, 2160, 96, 64, (32, 104, 176)
N = W // PW


def run(*args):
    print(" ".join(f'"{a}"' if " " in a else a for a in args), flush=True)
    subprocess.run(args, check=True)


def patches():
    """[(y, cb, cr)] in 10-bit limited-range codes, 40 per row"""
    a = [(c, 512, 512) for c in range(64, 64 + N)]  # black and the 39 codes above it
    b = [(int(round(v)), 512, 512) for v in np.linspace(104, 940, N)]  # up to the highest code
    # dark colours and near-greys: six directions of two sizes at three levels, then four slight tints
    d = [(24, 0), (-24, 0), (0, 24), (0, -24), (16, 16), (-16, -16)]
    c = [(y, 512 + u * k // 3, 512 + v * k // 3) for y, k in ((120, 1), (120, 3), (180, 1), (180, 3), (300, 1), (300, 3)) for u, v in d]
    c += [(400, 516, 508), (400, 508, 516), (600, 516, 508), (600, 508, 516)]
    return [a, b, c]


def draw_text(y, items):
    mask = Image.new("L", (W, H), 0); d = ImageDraw.Draw(mask)
    for x, top, size, text in items:
        d.text((x, top), text, fill=255, font=ImageFont.truetype(FONT, size))
    m = np.asarray(mask, dtype=np.float64) / 255; sel = m > 0
    y[sel] = np.round(64 + m[sel] * (round(64 + .35 * 876) - 64)).astype(np.uint16)


def picture(kind):
    y = np.full((H, W), 64, np.uint16); cb = np.full((H // 2, W // 2), 512, np.uint16); cr = cb.copy()
    for top, row in zip(TOPS, patches()):
        for i, (l, u, v) in enumerate(row):
            y[top:top + PH, i * PW:(i + 1) * PW] = l
            cb[top // 2:(top + PH) // 2, i * PW // 2:(i + 1) * PW // 2] = u
            cr[top // 2:(top + PH) // 2, i * PW // 2:(i + 1) * PW // 2] = v
    for i in range(16):  # the 16 codes above black, large
        y[900:1300, 320 + i * 200:320 + i * 200 + 160] = 65 + i
    draw_text(y, [(320, 700, 64, f"Black level test  -  {kind}"),
                  (320, 1340, 44, "16 bars, one step (10-bit codes 65 to 80) apart. Left of the first bar is black."),
                  (320, 1410, 44, "The measuring patches are in the strip at the top.")])
    return y, cb, cr


def encode(work, planes, name):
    """lossless (transform and quantiser bypassed, part of the Main 10 profile), so every code value arrives as written"""
    raw, hevc = os.path.join(work, name + ".yuv"), os.path.join(work, name + ".hevc")
    with open(raw, "wb") as f:
        for p in planes:
            f.write(p.astype("<u2").tobytes())
    tags = ("chromaloc=2:colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc:hdr10=1:max-cll=1000,200:"
            "master-display=G(8500,39850)B(6550,2300)R(35400,14600)WP(15635,16450)L(10000000,50)"
            if name != "sdr" else "colorprim=bt709:transfer=bt709:colormatrix=bt709")
    run(FFMPEG, "-hide_banner", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "-s", f"{W}x{H}", "-r", FPS,
        "-stream_loop", "-1", "-i", raw, "-frames:v", str(FRAMES), "-c:v", "libx265", "-preset", "veryfast",
        "-x265-params", f"lossless=1:keyint=48:min-keyint=48:range=limited:repeat-headers=1:aud=1:{tags}",
        "-bsf:v", "hevc_metadata=level=5.1", "-f", "hevc", hevc)  # x265 labels lossless video level 8.5, which players refuse
    return hevc


def exact(work, hevc, name, planes):
    """every patch has to decode to exactly its codes (all but its outer 8 samples), in an I and a later frame"""
    dec = os.path.join(work, name + ".dec.yuv"); n = W * H; bad = 0
    run(FFMPEG, "-hide_banner", "-loglevel", "error", "-y", "-i", hevc, "-vf", "select='eq(n\\,0)+eq(n\\,25)+eq(n\\,700)'", "-fps_mode", "passthrough",
        "-f", "rawvideo", "-pix_fmt", "yuv420p10le", dec)
    frames = np.fromfile(dec, "<u2").reshape(-1, n * 3 // 2)
    for fr in frames:
        for k, (pl, s) in enumerate(zip(planes, (slice(0, n), slice(n, n * 5 // 4), slice(n * 5 // 4, n * 3 // 2)))):
            got = fr[s].reshape(pl.shape).astype(int); d = 1 if k == 0 else 2
            for top in TOPS:
                for i in range(N):
                    a = (slice((top + 8) // d, (top + PH - 8) // d), slice((i * PW + 8) // d, ((i + 1) * PW - 8) // d))
                    bad += int(np.abs(got[a] - pl[a]).max() > 0)
    print(f"{name}: {len(frames)} frames, {bad} patches not exact", flush=True)
    if bad or len(frames) != 3:
        raise SystemExit("the encode does not keep the patches")


def dolby_vision(work, hevc):
    """the same base layer with plain profile 8.1 metadata"""
    js, rpu, dv = (os.path.join(work, f) for f in ("rpu.json", "rpu.bin", "dv_rpu.hevc"))
    with open(js, "w") as f:
        json.dump({"cm_version": "V40", "profile": "8.1", "length": FRAMES, "source_min_pq": 7, "source_max_pq": 3079,
                   "level6": {"max_display_mastering_luminance": 1000, "min_display_mastering_luminance": 50,
                              "max_content_light_level": 1000, "max_frame_average_light_level": 200},
                   "default_metadata_blocks": [{"Level1": {"min_pq": 0, "max_pq": 2780, "avg_pq": 1500}}]}, f, indent=2)
    run(DOVI_TOOL, "generate", "-j", js, "-o", rpu)
    run(DOVI_TOOL, "inject-rpu", "-i", hevc, "--rpu-in", rpu, "-o", dv)
    return dv


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    out, work = sys.argv[1:3]; os.makedirs(out, exist_ok=True); os.makedirs(work, exist_ok=True)
    with open(os.path.join(out, "patches.json"), "w") as f:
        json.dump({"tops": TOPS, "w": PW, "h": PH, "rows": patches()}, f)
    for kind, tag, name in (("Dolby Vision 8.1", "dv", "dv-p81"), ("HDR10", "hdr10", "hdr10"), ("SDR", "sdr", "sdr")):
        if len(sys.argv) > 3 and tag not in sys.argv[3:]:
            continue
        planes = picture(kind); hevc = encode(work, planes, tag); exact(work, hevc, tag, planes)
        if tag == "dv":
            hevc = dolby_vision(work, hevc)
        colour = [] if tag == "sdr" else ["--colour-matrix", "0:9", "--colour-range", "0:1", "--colour-transfer-characteristics", "0:16", "--colour-primaries", "0:9",
                                          "--chroma-siting", "0:1,1", "--max-content-light", "0:1000", "--max-frame-light", "0:200", "--max-luminance", "0:1000", "--min-luminance", "0:0.005"]
        run(MKVMERGE, "-q", "-o", os.path.join(out, name + ".mkv"), "--default-duration", f"0:{FPS}p", *colour, hevc)


if __name__ == "__main__":
    main()
