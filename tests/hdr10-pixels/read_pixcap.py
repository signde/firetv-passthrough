"""Compares the pixels recorded by pixcap.sh with the values of HDR10 Black Level Test 2.   py read_pixcap.py FILE.kmsg

The transmitter works with 12 bits, the video has 10: an exact pixel is the video's value times 4.

A recording counts only if it is complete, every capture has finished, HDR10 was playing, and the signal, the mode and the
helper's state are the same at its end as at its start. Otherwise nothing is measured and the exit code is 1."""
import collections, re, sys

W = 96  # width of a patch


def patches():
    """The three rows of 40 patches at the top of the video: 10-bit Y, Cb, Cr."""
    ends = [104 + (940 - 104) * i / 39 for i in range(40)]
    d = [(24, 0), (-24, 0), (0, 24), (0, -24), (16, 16), (-16, -16)]
    tint = [(y, 512 + u * k // 3, 512 + v * k // 3) for y, k in ((120, 1), (120, 3), (180, 1), (180, 3), (300, 1), (300, 3)) for u, v in d]
    tint += [(400, 516, 508), (400, 508, 516), (600, 516, 508), (600, 508, 516)]
    return [(c, 512, 512) for c in range(64, 104)], [(round(v), 512, 512) for v in ends], tint


ROWS = dict(zip((64, 136, 208), patches()))


def points():
    """The pixels that pixcap.sh reads, in its order: x and line."""
    at = [(96 * i + 48, line) for line in (64, 136, 208) for i in range(40)]  # every patch
    at += [(96 * i + 48 + k, 63 + k) for k in (1, 2, 3) for i in range(40)]  # neighbours
    at += [(136 + x, line) for line in (60, 61, 62, 63) for x in range(16)] + [(144, 64)] * 24  # one patch, one pixel
    return at + [(96 * i + 49, 208) for i in range(40)]  # coloured patches, odd pixel


def read(path):
    """The last run in the file: what its start and its end say, and its pixels."""
    reg, got, on, first, last = {}, [], False, None, None
    for s in open(path, encoding="utf-8", errors="replace"):
        if "pixcap start" in s:  # the log can still hold an earlier run
            reg, got, on, first, last = {}, [], True, dict(re.findall(r"(\w+)=(\S+)", s.split("pixcap start")[1])), None
        if "pixcap end" in s and on: on, last = False, dict(re.findall(r"(\w+)=(\S+)", s.split("pixcap end")[1]))
        if not on: continue
        m = re.search(r"write (\w+) to HDMI reg\[(\w+)\]", s)
        if m: reg[int(m[2], 16)] = int(m[1], 16)
        m = re.search(r"hw: HDMI reg\[(\w+)\]=(\w+)", s)
        if m:
            a = int(m[1], 16); reg[a] = int(m[2], 16)
            if a == 0xddd:  # the last one of a pixel; a line of the log can be missing
                w = lambda lo: reg[lo] | reg[lo + 1] << 8 if lo in reg and lo + 1 in reg else None
                got.append((w(0xdd4), w(0xdd6), w(0xdd8), w(0xdda), w(0xddc), reg.get(0xdd1)))
                for k in (0xdd1, 0xdd8, 0xdd9, 0xdda, 0xddb, 0xddc, 0xddd): reg.pop(k, None)
    return first, last, got


def faults(first, last, got):
    """Why a recording cannot be used."""
    if first is None: return ["no start line"]
    bad = [] if last is not None else ["no end line: it was cut off"]
    for k in ("signal", "mode", "active"):
        a, b = first.get(k), (last or {}).get(k)
        if a is None: bad.append(f"the start does not say the {k}")
        elif last is not None and a != b: bad.append(f"{k} changed from {a} to {b}")
    if "signal" in first and not first["signal"].startswith("HDR10"): bad.append(f"signal {first['signal']}, not HDR10")
    if first.get("active", "Y") not in ("Y", "N"): bad.append(f"unknown helper state {first['active']}")
    want = points()
    if len(got) != len(want): bad.append(f"{len(got)} pixels instead of {len(want)}")
    if any(None in g for g in got): bad.append(f"{sum(None in g for g in got)} pixels with missing values")
    unfinished = sum(g[5] not in (0, None) for g in got)
    if unfinished: bad.append(f"{unfinished} captures not finished")
    if len(got) == len(want) and [g[:2] for g in got] != want: bad.append("other pixels than pixcap.sh reads")
    return bad


def video(x, line):
    row = ROWS[min(ROWS, key=lambda r: abs(r - line))]
    return row[x // W]


def main(path):
    first, last, got = read(path)
    name, bad = path.replace(chr(92), "/").split("/")[-1], faults(first, last, got)
    if bad:
        print(f"== {name}: NOT USABLE: " + "; ".join(bad))
        return False
    active = first["active"]
    print(f"== {name}: fix {'on' if active == 'Y' else 'off'}, {first['signal']}, {first['mode']}, {len(got)} pixels")
    one, near, block, same = got[:120], got[120:240], got[240:304], got[304:328]
    y = [(g[2], 4 * video(g[0], g[1])[0]) for g in got]
    print(f"brightness: {sum(a == b for a, b in y)} of {len(y)} exact; largest difference {max(abs(a - b) for a, b in y) / 4:.2f} ten-bit steps; "
          f"values that are a multiple of 16 (8 bits): {sum(a % 16 == 0 for a, _ in y)} of {len(y)}")
    lost = [a for a, b in y if b % 16]
    print(f"  of the {len(lost)} pixels whose 9th or 10th bit is used in the video, {sum(a == b for a, b in y if b % 16)} arrive exact")
    if active != "Y":
        c = [(v, 4 * p) for g in got for v, p in zip(g[3:5], video(g[0], g[1])[1:])]
        print(f"colour: {sum(a == b for a, b in c)} of {len(c)} exact, multiples of 16: {sum(a % 16 == 0 for a, _ in c)}")
    else:  # 4:2:2: one colour value per pixel, in the Cr register: Cb on even pixels, Cr on odd ones
        for odd, name in ((0, "Cb"), (1, "Cr")):
            v = [(g[4], video(g[0], g[1])) for g in got if g[0] % 2 == odd]
            c = [(a, p[1 + odd]) for a, p in v if p[1:] != (512, 512)]
            print(f"colour, {name} ({'odd' if odd else 'even'} pixels): {sum(a == 4 * p[1 + odd] for a, p in v)} of {len(v)} exact; "
                  f"in coloured patches {sum(a == 4 * b for a, b in c)} of {len(c)}")
    print("codes 64 to 79, video x 4:", " ".join(str(4 * video(g[0], g[1])[0]) for g in one[:16]))
    print("        at the HDMI output:", " ".join(str(g[2]) for g in one[:16]))
    for j in range(3): print("       a neighbour of it :", " ".join(str(g[2]) for g in near[40 * j:40 * j + 16]))
    print("16 x 4 pixels of the patch with code 65 (260 is exact):")
    for j in range(4): print("   ", " ".join(f"{g[2]:4d}" for g in block[16 * j:16 * j + 16]))
    print(f"   average {sum(g[2] for g in block) / len(block):.1f}")
    print("one pixel of it, 24 times:", dict(collections.Counter(g[2] for g in same)))
    return True


if __name__ == "__main__":
    ok = []
    for p in sys.argv[1:]: ok.append(main(p)); print()
    sys.exit(not ok or not all(ok))
