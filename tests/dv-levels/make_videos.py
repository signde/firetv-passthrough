#!/usr/bin/env python3
"""Makes the four test videos. In every picture, every field of every level has another value, close to
neutral, so a recording shows which levels arrive, unchanged or not, and on which picture.
Level 1's maximum is 2100 + the picture's number. The picture itself is grey with a moving box, the sound is silence.

usage: python3 make_videos.py OUT_DIR WORK_DIR     (needs ffmpeg with libx265, dovi_tool and mkvmerge)
"""
import json
import os
import subprocess
import sys

N = 512         # pictures, 21 s
FPS = "24000/1001"
VIDEOS = (      # name, height, CM4.0, level 5: None = 0, 8, 16, 24 lines in turn, else lines above and below
    ("cm40", 2160, True, None),
    ("cm29", 2160, False, None),
    ("cropped-no-bars", 1600, True, 0),
    ("cropped-old-bars", 1600, True, 280),
)


def run(*command):
    r = subprocess.run(command, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"{' '.join(command)}\n{r.stdout[-2000:]}{r.stderr[-2000:]}")


def near(n, k):
    """a value close to neutral (2048) that changes with every picture, different for every field k"""
    return 2048 + (n * (7 + k % 11) + 13 * k) % 101 - 50


def trims(n, k):
    return dict(trim_slope=near(n, k), trim_offset=near(n, k + 1), trim_power=near(n, k + 2),
                trim_chroma_weight=near(n, k + 3), trim_saturation_gain=near(n, k + 4), ms_weight=near(n, k + 5))


def levels(n, cm40, bar):
    part = n // 128
    bar = 8 * (n // 32 % 4) if bar is None else bar
    out = [{"Level1": dict(min_pq=10 + n % 50, max_pq=2100 + n, avg_pq=1300 + n)}]
    for i, target in enumerate((2081, 2851, 3079)):
        out.append({"Level2": dict(target_max_pq=target, **trims(n, 6 * i))})
    if cm40:
        out.append({"Level3": dict(min_pq_offset=near(n, 40), max_pq_offset=near(n, 41), avg_pq_offset=near(n, 42))})
    out.append({"Level4": dict(anchor_pq=1000 + n, anchor_power=near(n, 30))})
    out.append({"Level5": dict(active_area_left_offset=0, active_area_right_offset=0,
                               active_area_top_offset=bar, active_area_bottom_offset=bar)})
    if not cm40:
        return out
    size = (10, 13, 19, 10)[part]       # the last part has four level 8 trims in each picture
    for i, target in enumerate((1, 37, 48, 49)[:4 if part == 3 else 3]):
        k = 50 + 20 * i
        v = dict(length=size, target_display_index=target, **trims(n, k))
        if size >= 13:
            v.update(target_mid_contrast=near(n, k + 6), clip_trim=near(n, k + 7))
        if size >= 19:
            v.update({f"saturation_vector_field{j}": 128 + (n * (3 + j) + i) % 21 - 10 for j in range(6)})
        out.append({"Level8": v})
    out.append({"Level9": dict(length=1, source_primary_index=2 * (part % 2))})
    out.append({"Level11": dict(content_type=1 + part % 2, whitepoint=n % 8, reference_mode_flag=bool(n % 2))})
    return out


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    out, work = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    os.makedirs(work, exist_ok=True)
    for height in (2160, 1600):
        run("ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", f"color=c=0x505050:s=3840x{height}:r={FPS}",
            "-f", "lavfi", "-i", f"color=c=0x707070:s=320x320:r={FPS}", "-filter_complex",
            f"[0][1]overlay=x='mod(n*8,3520)':y={height // 2 - 160},format=yuv420p10le", "-frames:v", str(N),
            "-c:v", "libx265", "-preset", "fast", "-x265-params",
            "crf=24:keyint=32:min-keyint=32:scenecut=0:open-gop=0:level-idc=5.1:high-tier=1:repeat-headers=1:aud=1:"
            "vbv-maxrate=30000:vbv-bufsize=30000:hrd=1:range=limited:colorprim=bt2020:transfer=smpte2084:"
            "colormatrix=bt2020nc:chromaloc=2:hdr10=1:max-cll=1000,200:"
            "master-display=G(8500,39850)B(6550,2300)R(35400,14600)WP(15635,16450)L(10000000,50):log-level=error",
            "-f", "hevc", os.path.join(work, f"{height}.hevc"))
    # The player times the picture by the sound. Without a sound track it stopped after a few pictures.
    sound = os.path.join(work, "silence.ac3")
    run("ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo", "-t", "21.4",
        "-c:a", "ac3", "-b:a", "96k", sound)
    for name, height, cm40, bar in VIDEOS:
        js, rpu, dv = (os.path.join(work, f"{name}.{e}") for e in ("json", "rpu", "hevc"))
        shots = [dict(start=s, duration=32, metadata_blocks=[], frame_edits=[
            dict(edit_offset=o, metadata_blocks=levels(s + o, cm40, bar)) for o in range(32)]) for s in range(0, N, 32)]
        with open(js, "w") as f:
            json.dump(dict(cm_version="V40" if cm40 else "V29", profile="8.1", length=N, shots=shots, level6=dict(
                max_display_mastering_luminance=1000, min_display_mastering_luminance=50,
                max_content_light_level=1000, max_frame_average_light_level=200)), f)
        run("dovi_tool", "generate", "-j", js, "-o", rpu)
        run("dovi_tool", "inject-rpu", "-i", os.path.join(work, f"{height}.hevc"), "--rpu-in", rpu, "-o", dv)
        mkv = os.path.join(out, f"{name}.mkv")
        run("mkvmerge", "-q", "-o", mkv, "--default-duration", f"0:{FPS}p", dv, sound)
        run("dovi_tool", "extract-rpu", mkv, "-o", os.path.join(work, "back.rpu"))
        with open(rpu, "rb") as a, open(os.path.join(work, "back.rpu"), "rb") as b:
            if a.read() != b.read():
                raise SystemExit(f"{name}: the metadata is not as made")
        print(f"{name}.mkv: {os.path.getsize(mkv) / 1e6:.1f} MB", flush=True)


if __name__ == "__main__":
    main()
