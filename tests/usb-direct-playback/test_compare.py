"""Tests compare.py with recordings made here, right ones and wrong ones: python3 test_compare.py"""
import tempfile
from pathlib import Path
import numpy as np
import compare
import make_tracks
from compare import load, SOURCES
rng = np.random.default_rng(1)
tracks = tempfile.TemporaryDirectory(); files = Path(tracks.name); make_tracks.main(files)
def scaled(name, gain, off=0.0):
    src = load(files / name, name.split(".")[1]).astype(float)
    if name.endswith("s32"): return np.floor(src * gain + 0.5 + off).astype("<i4").tobytes()
    v = np.floor(src / 256 * gain + 0.5 + (rng.random(src.shape) - rng.random(src.shape)) * (np.max(gain) != 1)).astype("<i4")
    return v.view(np.uint8).reshape(-1, 4)[:, :3].tobytes()
def ramp(n=132300, length=882, low=0.01):
    g = np.ones(n); g[40000:70000] = low
    g[40000:40000 + length] = np.linspace(1, low, length); g[70000:70000 + length] = np.linspace(low, 1, length); return g[:, None]
def smaller(name, gain, kind, dither=True):
    v = load(files / name, "s32").astype(float) * gain / compare.STEP[kind]
    v = np.floor(v + 0.5 + (rng.random(v.shape) - rng.random(v.shape)) * dither).astype("<i4")
    return v.astype("<i2").tobytes() if kind == "s16" else v.view(np.uint8).reshape(-1, 4)[:, :3].tobytes()
def run(items, extra=None):
    with tempfile.TemporaryDirectory() as t:
        t = Path(t); plays = ""; log = "1 open 0: 96000 Hz s32 2 ch, after 0 refused\n"  # a sound before the tracks
        for i, (name, label, data) in enumerate(items, 1):
            rate, kind = SOURCES[name], (label.split() + [name.split(".")[1]])[1]
            if label.startswith("mixer") and data: rate, kind = {"mixer usb11": (48000, "s16"), "mixer itself": (rate, "s16")}.get(label, (96000, "s32"))
            (t / f"usb_cap.{i}.raw").write_bytes(data or b""); log += f"1 open {i}: {rate} Hz {kind} 2 ch, after 0 refused\n"
            plays += f"== {name} {'mixer' if label.startswith('mixer') else label}\nplaying it\n" + "done after 3 s\n" * (label != "mixer late")
        if extra: log += "1 open {}: {} Hz {} 2 ch, after 0 refused\n".format(len(items) + 1, *extra)
        (t / "usb_cap.log").write_text(log); (t / "plays.txt").write_text(plays); return compare.main(t, files)
b, a = "b44.s32", "a48.s24"; pad = bytes(8 * 300)
good = [(b, "4", pad + scaled(b, 0.0141) + pad), (b, "20", scaled(b, 0.3)), (b, "30", scaled(b, 1)), (a, "20", scaled(a, 0.3)),
        (a, "30", scaled(a, 1)), (b, "change", scaled(b, ramp()))]
assert run(good)
for i, bad in ((0, scaled(b, 0.0141)[:-8000]), (0, scaled(b, 0.5)), (1, scaled(b, 0.3, 0.4)), (1, scaled(b, np.array([0.3, 0.29]))),
               (1, bytes(1058400)), (2, scaled(b, 0.999)), (3, scaled(a, 0.3)[:-600]), (4, scaled(a, 0.99)),
               (5, scaled(b, ramp(length=2))), (5, scaled(b, 1)), (5, scaled(b, ramp(length=3000))),
               (2, scaled(b, 1)[:8 * 9000] + bytes(8 * 224) + scaled(b, 1)[8 * 9000:])):
    items = list(good); items[i] = (*good[i][:2], bad); assert not run(items), i
n, m = "n44.s32", "m44.s32"
small = [(n, "30 s16", smaller(n, 1, "s16", False)), (a, "mixer", bytes(800)), (n, "12 s16", smaller(n, 0.063, "s16")),
         (m, "30 s24", smaller(m, 1, "s24", False)), (b, "30 s24", smaller(b, 1, "s24")), (b, "12 s24", smaller(b, 0.063, "s24"))]
assert run(small)
for i, bad in ((0, smaller(n, 1, "s16")), (1, None), (2, smaller(n, 0.063, "s16")[:-600]), (2, bytes(529200)), (3, smaller(m, 1, "s24")),
               (4, smaller(b, 1, "s24")[3:]), (5, smaller(b, 0.063, "s16"))):
    items = list(small); items[i] = (*small[i][:2], bad); assert not run(items), i
# In USB 1.1 mode the mixer's format is one that direct tracks have too.
usb11 = [(n, "30 s16", smaller(n, 1, "s16", False)), ("n48.s32", "30 s16", smaller("n48.s32", 1, "s16", False)),
         ("a192.s32", "mixer usb11", bytes(800)), (n, "12 s16", smaller(n, 0.063, "s16"))]
assert run(usb11)
assert not run([*usb11[:2], ("a192.s32", "mixer itself", bytes(800)), usb11[3]])     # it went direct after all
assert not run(usb11, extra=(44100, "s16")) and run(usb11, extra=(96000, "s32"))      # another direct opening, and a sound
assert not run([small[0], (a, "mixer late", bytes(800))]) and not run([(b, "30", smaller(b, 1, "s24"))])
print("PASS: comparing recordings")
