"""Does the measured blur look like color being enlarged to every pixel and then halved again?

usage: python3 round_trip.py

Takes the same filter for both ways and looks for the taps that come closest to the measured weights. A good fit is a hint, not proof.
"""
import numpy as np

MEASURED = [.026, -.066, .104, .869, .101, -.067, .026]  # from captures/usual.bin.gz, own color column in the middle
KNOWN = {"4 taps (-1 9 9 -1)/16": [9 / 16, -1 / 16], "6 taps (3 -25 150 ...)/256": [150 / 256, -25 / 256, 3 / 256],
         "8 taps, HEVC half-way filter": [40 / 64, -11 / 64, 4 / 64, -1 / 64], "8 taps, ETSI GS CCM 001": [2456 / 4096, -524 / 4096, 94 / 4096, 22 / 4096]}


def there_and_back(half):
    """weights of the own color column and the next four. half: taps at 1/2, 3/2, ... columns. Every second pixel is made by the filter and mixed in again on the way back."""
    f = np.r_[half[::-1], half]; n = len(half); r = np.zeros(4 * n + 11); mid = len(r) // 2; r[mid] = .5
    for i, a in enumerate(f):
        for j, b in enumerate(f):
            r[mid + i + j - 2 * n + 1] += .5 * a * b
    return r[mid:mid + 5]


def main():
    m = np.array(MEASURED); m = (m + m[::-1]) / 2; m = np.r_[m[3:] / m.sum(), 0]; show = lambda w: " ".join(f"{v:+.4f}" for v in w); rng = np.random.default_rng(1)
    print(f"{'color columns away':32}" + " ".join(f"{k:7d}" for k in range(5)) + f"\n{'measured, left and right':32}{show(m)}")
    for name, half in KNOWN.items():
        w = there_and_back(np.array(half)); print(f"{name:32}{show(w)}   largest gap {np.abs(w - m).max():.4f}")
    for taps in (2, 3, 4):  # free taps, as a random search from several starts
        full = lambda x: np.r_[.5 - sum(x), x]; best = None
        for _ in range(8):
            x = rng.normal(0, .1, taps - 1); step = .05; error = ((there_and_back(full(x)) - m) ** 2).sum()
            for i in range(2500):
                y = x + rng.normal(0, step, taps - 1); e = ((there_and_back(full(y)) - m) ** 2).sum()
                if e < error:
                    x, error = y, e
                elif i % 40 == 39:
                    step *= .9
            if best is None or error < best[0]:
                best = error, full(x)
        w = there_and_back(best[1]); print(f"{f'best {2 * taps} taps':32}{show(w)}   largest gap {np.abs(w - m).max():.4f}   taps {show(np.r_[best[1][::-1], best[1]])}")


if __name__ == "__main__":
    main()
