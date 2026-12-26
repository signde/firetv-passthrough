#!/usr/bin/env python3
"""Checks compare.py with made-up recordings: it has to find what was changed in them.   python3 test_compare.py"""
import os
import struct
import tempfile

import compare


def level(kind, *values):
    return kind, b"".join(v.to_bytes(2, "big") for v in values)


def record(number, levels):
    body = bytes(70) + bytes([len(levels)]) + b"".join(len(v).to_bytes(4, "big") + bytes([k]) + v for k, v in levels)
    words = (len(body) << 8 | body[0]).to_bytes(4, "little") + body[1:]
    words += bytes(-len(words) % 4)
    return struct.pack("<QQIIHHI", 1, 1, number, 1, 0, 0, len(words) // 4) + words.ljust(816, b"\0")


def check(records, want):
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "x.bin")
        with open(path, "wb") as f:
            f.write(b"".join(records))
        start, stats, bars, unread = compare.compare(compare.load(path), want)
    return start, {k: dict(v) for k, v in stats.items()}, bars, unread


film = [[level(1, 10, 2100 + i, 1300), level(4, i, i), level(5, 0, 0, 280, 280)] for i in range(50)]
zero = level(5, 0, 0, 0, 0)

# playing started at picture 7, all as in the film
start, stats, bars, unread = check([record(i, film[i + 7]) for i in range(20)], film)
assert (start, unread) == (7, 0) and all(v == {"same": 20} for v in stats.values()) and bars == [[7, 26, (0, 0, 280, 280)]]

# a menu at picture 10: the same picture is sent again with zeros, and all that follow are still compared with their own
r = [record(i, film[i]) for i in range(11)] + [record(i, film[i][:2] + [zero]) for i in range(10, 20)]
start, stats, bars, _ = check(r, film)
assert start == 0 and stats[1] == stats[4] == {"same": 21} and stats[5] == {"same": 11, "changed": 10}
assert bars == [[0, 10, (0, 0, 280, 280)], [10, 19, (0, 0, 0, 0)]]

# level 4 left out, then that of the picture before, an added level 6, and one record that can't be read
r = [record(i, [film[i][0], film[i][2]]) for i in range(5)] + [record(5, [film[5][0], film[4][1], film[5][2], level(6, 1, 2, 3, 4)])]
broken = bytearray(record(6, film[6]))
broken[32 + 3 + 70] = 9     # nine levels, but three are there
_, stats, _, unread = check(r + [bytes(broken)], film)
assert stats[4] == {"not sent": 5, "changed": 1} and stats[6] == {"added": 1} and unread == 1

# two of three trims
trims = [level(8, i) for i in range(3)]
_, stats, _, _ = check([record(i, film[i] + trims[:2]) for i in range(5)], [f + trims for f in film])
assert stats[8] == {"in part": 5}
print("PASS: compare.py finds missing, changed, added and repeated metadata")
