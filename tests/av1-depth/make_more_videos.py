"""Makes the two other AV1 test videos, 90 s each, with the pattern of ../hd-deinterlacer.

usage: python3 make_more_videos.py OUT_DIR WORK_DIR [av1-10-grain|av1-10-60fps]...       (both without a name)

av1-10-grain keeps its film grain apart (libaom's test pattern 1); the player has to add it. Read its captures with grain.py.
Needs the same programs as ../hd-deinterlacer/make_videos.py.
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "hd-deinterlacer"))
import make_videos as M

VIDEOS = {"av1-10-grain": ("24000/1001", ["-aom-params", "film-grain-test=1"]), "av1-10-60fps": ("60000/1001", [])}

if __name__ == "__main__":
    if len(sys.argv) < 3 or set(sys.argv[3:]) - set(VIDEOS):
        raise SystemExit(__doc__)
    for folder in sys.argv[1:3]:
        os.makedirs(folder, exist_ok=True)
    for name in sys.argv[3:] or VIDEOS:
        M.FPS, extra = VIDEOS[name]; M.CODECS[name] = ("yuv420p10le", [*M.AV1, *extra]); M.make(name, *sys.argv[1:3])
