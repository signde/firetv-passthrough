"""Checks read_pixcap.py with made-up recordings: good ones are measured, all others are refused."""
import contextlib, io, pathlib, sys, tempfile

sys.path.insert(0, str(pathlib.Path(__file__).parent))
import read_pixcap as r

START = {"signal": "HDR10-GAMMA_ST2084", "mode": "2160p24hz", "active": "Y"}


def log(start=START, end=START, bits=12, points=None, unfinished=(), lose=()):
    """What pixcap.sh leaves in the kernel log: the pixels of the video, cut to this many bits."""
    mark = lambda what, d: f"12,1,1,-;pixcap {what} " + " ".join(f"{k}={v}" for k, v in d.items())
    out, step = [mark("start", start)], 1 << (12 - bits)
    for n, (x, line) in enumerate(r.points() if points is None else points):
        for a, v in ((0xdd4, x & 255), (0xdd5, x >> 8), (0xdd6, line & 255), (0xdd7, line >> 8), (0xdd1, 1)):
            out.append(f"6,1,1,-;hdmitx21: write {v:x} to HDMI reg[{a:x}]")
        y, cb, cr = (4 * v // step * step for v in r.video(x, line))
        if start.get("active") == "Y": cr = cr if x & 1 else cb  # 4:2:2
        for a, v in ((0xdd1, n in unfinished), (0xdd8, y & 255), (0xdd9, y >> 8), (0xdda, cb & 255), (0xddb, cb >> 8), (0xddc, cr & 255), (0xddd, cr >> 8)):
            if (n, a) not in lose: out.append(f"6,1,1,-;hdmitx21: hw: HDMI reg[{a:x}]={v:x}")
    return "\n".join(out + ([mark("end", end)] if end else [])) + "\n"


def run(text):
    with tempfile.TemporaryDirectory() as d, contextlib.redirect_stdout(io.StringIO()) as out:
        p = pathlib.Path(d) / "x.kmsg"
        p.write_text(text, encoding="utf-8")
        ok = r.main(str(p))
    return ok, out.getvalue()


def good(text, *parts):
    ok, out = run(text)
    assert ok and all(p in out for p in parts), out


def bad(text, why):
    ok, out = run(text)
    assert not ok and "NOT USABLE" in out and why in out and "exact" not in out, out


P, OFF = r.points(), {**START, "active": "N"}
good(log(), "fix on", "368 of 368 exact", "238 arrive exact", "40 of 40")
good(log(OFF, OFF, bits=8), "fix off", "368 of 368\n", "used in the video, 0 arrive exact")
good(log(OFF, OFF, bits=8) + log(), "fix on", "368 of 368 exact")  # the log still holds an earlier run
good(log(end=None) + log(), "fix on")
bad("", "no start line")
bad(log(end=None), "no end line")
bad(log() + log(end=None), "no end line")
bad(log(points=P[:200]), "200 pixels instead of 368")
bad(log(points=[]), "0 pixels")
bad(log(points=P[:-1] + [(97, 208)]), "other pixels")
bad(log(unfinished=(17, 300)), "2 captures not finished")
bad(log(lose=((0, 0xdd9),)), "1 pixels with missing values")
bad(log(lose=((5, 0xdd8),)), "1 pixels with missing values")  # not filled in from the pixel before
bad(log(lose=((9, 0xdd1),)), "1 captures not finished")
bad(log(lose=((9, 0xddd),)), "367 pixels")
bad(log(end={**START, "mode": "2160p60hz"}), "mode changed from 2160p24hz to 2160p60hz")
bad(log(end=OFF), "active changed from Y to N")
bad(log(end={**START, "signal": "SDR"}), "signal changed")
bad(log({**START, "signal": "SDR"}, {**START, "signal": "SDR"}), "not HDR10")
bad(log({"active": "Y"}, {"active": "Y"}), "does not say the mode")
bad(log({**START, "active": "?"}, {**START, "active": "?"}), "unknown helper state")
print("PASS: complete pixel recordings are measured, all others are refused")
