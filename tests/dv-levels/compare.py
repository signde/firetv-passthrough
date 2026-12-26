#!/usr/bin/env python3
"""Compares the Dolby Vision metadata the Cube sent (record.sh) with the film's own:
which levels arrive, with the same values, and on the right picture.

usage: python3 compare.py RECORDING.bin[.gz] FILM.mkv     (needs dovi_tool and numpy)
"""
import collections
import gzip
import json
import os
import subprocess
import sys
import tempfile

import numpy as np

RECORD, HEAD, WORDS = 848, 32, 204      # struct record in recorder/ftav_dvrec.c
NAMES = {1: "brightness", 2: "CM2.9 trims", 3: "brightness offsets", 4: "global dimming",
         5: "black bars", 6: "HDR10 values", 8: "CM4.0 trims", 9: "source colours",
         10: "target display", 11: "content type", 254: "version"}


def wire(block):
    """a level as dovi_tool shows it -> (level, its bytes in the metadata)"""
    (name, v), = block.items()
    level = int(name[5:])

    def u16(*keys):
        return b"".join((int(v[k]) & 0xffff).to_bytes(2, "big") for k in keys)

    def u8(*keys):
        return bytes(int(v[k]) for k in keys)

    trims = ("trim_slope", "trim_offset", "trim_power", "trim_chroma_weight",
             "trim_saturation_gain", "ms_weight")
    if level == 1:
        out = u16("min_pq", "max_pq", "avg_pq")
    elif level == 2:
        out = u16("target_max_pq", *trims)
    elif level == 3:
        out = u16("min_pq_offset", "max_pq_offset", "avg_pq_offset")
    elif level == 4:
        out = u16("anchor_pq", "anchor_power")
    elif level == 5:
        out = u16(*(f"active_area_{side}_offset" for side in ("left", "right", "top", "bottom")))
    elif level == 6:
        out = u16("max_display_mastering_luminance", "min_display_mastering_luminance",
                  "max_content_light_level", "max_frame_average_light_level")
    elif level == 8:
        size = v["length"]
        out = u8("target_display_index") + u16(*trims)
        if size >= 13:
            out += u16("target_mid_contrast", "clip_trim")
        if size >= 19:
            out += u8(*(f"saturation_vector_field{i}" for i in range(6)))
        if size >= 25:
            out += u8(*(f"hue_vector_field{i}" for i in range(6)))
    elif level == 9:
        out = u8("source_primary_index")
        if v["length"] > 1:
            out += u16(*(f"source_primary_{c}_{a}" for c in ("red", "green", "blue", "white") for a in "xy"))
    elif level == 10:
        out = u8("target_display_index") + u16("target_max_pq", "target_min_pq") + u8("target_primary_index")
        if v["length"] > 5:
            out += u16(*(f"target_primary_{c}_{a}" for c in ("red", "green", "blue", "white") for a in "xy"))
    elif level == 11:
        out = bytes([v["content_type"], v["whitepoint"] | (16 if v["reference_mode_flag"] else 0),
                     v.get("reserved_byte2", 0), v.get("reserved_byte3", 0)])
    elif level == 254:
        out = u8("dm_mode", "dm_version_index")
    else:
        raise SystemExit(f"level {level} is not known here")
    return level, out


def film(path):
    """the levels of every picture of a film"""
    with tempfile.TemporaryDirectory() as d:
        rpu, js = os.path.join(d, "x.rpu"), os.path.join(d, "x.json")
        subprocess.run(["dovi_tool", "extract-rpu", path, "-o", rpu], check=True, capture_output=True)
        subprocess.run(["dovi_tool", "export", "-i", rpu, "-d", f"all={js}"], check=True, capture_output=True)
        with open(js) as f:
            pictures = [p["vdr_dm_data"] for p in json.load(f)]
    return [[wire(b) for k in ("cmv29_metadata", "cmv40_metadata")
             for b in (p.get(k) or {}).get("ext_metadata_blocks", [])] for p in pictures]


def unpack(words):
    """what the chip was given -> levels, None if it can't be read"""
    size = int(words[0]) >> 8
    if not 71 <= size <= 4 * (len(words) - 1) + 1:
        return None
    b = bytes([int(words[0]) & 255]) + words[1:].astype("<u4").tobytes()[:size - 1]
    at, out = 71, []
    for _ in range(b[70]):
        n = int.from_bytes(b[at:at + 4], "big")
        if at + 5 + n > size:
            return None
        out.append((b[at + 4], b[at + 5:at + 5 + n]))
        at += 5 + n
    return out if at == size else None


def load(path):
    with (gzip.open if path.endswith(".gz") else open)(path, "rb") as f:
        data = f.read()
    if not data or len(data) % RECORD:
        raise SystemExit(f"{path}: {len(data)} bytes is not a recording")
    out = []
    for i in range(0, len(data), RECORD):
        number = int(np.frombuffer(data, "<u4", 1, i + 16)[0])
        n = int(np.frombuffer(data, "<u4", 1, i + 28)[0])
        out.append((number, unpack(np.frombuffer(data, "<u4", WORDS, i + HEAD)[:n]) if n else None))
    return out


def place(records, want):
    """Where in the film did playing start? The decoder counts pictures from 0 there, and level 1 tells where that is."""
    one = collections.defaultdict(list)
    for i, levels in enumerate(want):
        one[dict(levels).get(1)].append(i)
    votes = collections.Counter((i - number) % len(want) for number, levels in records if levels
                                for i in one[dict(levels).get(1)])
    if not votes:
        raise SystemExit("no picture of this film in the recording")
    return votes.most_common(1)[0][0]


def compare(records, want):
    start, stats = place(records, want), collections.defaultdict(collections.Counter)
    bars, unread = [], 0
    for number, levels in records:
        if levels is None:
            unread += 1
            continue
        i = (number + start) % len(want)
        for level in {k for k, _ in want[i]} | {k for k, _ in levels}:
            a = [v for k, v in want[i] if k == level]
            b = [v for k, v in levels if k == level]
            stats[level]["same" if a == b else "not sent" if not b else "added" if not a else
                         "in part" if all(v in a for v in b) else "changed"] += 1
        sent = next((tuple(np.frombuffer(v, ">u2").tolist()) for k, v in levels if k == 5), None)
        if not bars or bars[-1][2] != sent:
            bars.append([i, i, sent])
        bars[-1][1] = i
    return start, stats, bars, unread


def report(records, want):
    start, stats, bars, unread = compare(records, want)
    print(f"{len(records)} records, the first is picture {(records[0][0] + start) % len(want)} of the film, {unread} can't be read")
    columns = ("same", "in part", "changed", "not sent", "added")
    print(f"{'level':24}" + "".join(f"{c:>10}" for c in columns))
    for level in sorted(stats):
        print(f"{level:3} {NAMES.get(level, ''):20}" + "".join(f"{stats[level][c]:10}" for c in columns))
    print("level 5 as sent (left, right, top, bottom):")
    for first, last, sent in bars[:40]:
        print(f"  pictures {first:4} to {last:4}: {sent if sent else 'none'}")
    if len(bars) > 40:
        print(f"  and {len(bars) - 40} more changes")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    report(load(sys.argv[1]), film(sys.argv[2]))
