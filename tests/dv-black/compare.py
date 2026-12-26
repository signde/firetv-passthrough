"""Compares captures of Black Level Test 1 (DV) with the correction off and on, by visible error (dE-ITP, BT.2124).

usage: python3 compare.py patches.json CAPTURE.bin[.gz]...      near black = 10-bit codes 65 to 103,
top = the highest code, 10,000 nits
"""
import os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import decode as D

A, B = 17128 / 16384, -372 / 16384
MIX = np.array([[A, B, B], [B, A, B], [B, B, A]]); IPT = np.array([[.4, .4, .2], [4.455, -4.851, .396], [.8056, .3572, -1.1628]])
LMS = np.array([[1688, 2146, 262], [683, 2951, 462], [99, 309, 3688]]) / 4096
ICTCP = np.array([[2048, 2048, 0], [6610, -13613, 7003], [17933, -17390, -543]]) / 4096


def ictcp(ipt):
    """12-bit I, P, T as sent -> ICtCp of the light the display is asked for"""
    v = (ipt - [0, 2048, 2048]) / 4095; mixed = D.pq_inv(np.clip(v @ np.linalg.inv(IPT).T, 0, 1)); lms = np.maximum(mixed @ np.linalg.inv(MIX).T, 0); return D.pq(lms) @ ICTCP.T


def de(a, b):
    d = ictcp(a) - ictcp(b); return 720 * np.sqrt(d[:, 0] ** 2 + (d[:, 1] / 2) ** 2 + d[:, 2] ** 2)


def main():
    box, val = D.patches(sys.argv[1]); near, mid, col = slice(1, 40), slice(40, 79), slice(80, 120); rows = []
    print(f"{'capture':20} {'I near black':>13} {'I greys':>8} {'I colours':>10} {'top':>6} {'P greys':>8} {'T greys':>8} {'P col':>6} {'T col':>6} | dE near black  greys  colours  all   worst")
    for p in sys.argv[2:]:
        exp, f = D.dv(D.read(p), box, val); g = f[0][4]; d = g - exp; e = de(g, exp)
        print(f"{os.path.basename(p).split('.')[0]:20} {d[near, 0].mean():+13.2f} {d[mid, 0].mean():+8.2f} {d[col, 0].mean():+10.2f} {d[79, 0]:+6.1f} {d[:80, 1].mean():+8.2f} {d[:80, 2].mean():+8.2f} {d[col, 1].mean():+6.2f} {d[col, 2].mean():+6.2f} | "
              f"{e[near].mean():13.2f} {e[mid].mean():6.2f} {e[col].mean():8.2f} {e.mean():5.2f} {e.max():7.2f}")
    rounded = np.round(exp); e = de(rounded, exp); print(f"{'best a 12-bit link can do':20} dE near black {e[near].mean():.2f}, greys {e[mid].mean():.2f}, colours {e[col].mean():.2f}, all {e.mean():.2f}")


if __name__ == "__main__":
    main()
