# Measuring the soft color of 4K Dolby Vision

Everything needed to repeat the measurements in signde/firetv-passthrough#31 on a rooted Cube 3
(PS7718), or to check them from the outside over HDMI. Nothing here goes into the module ZIP.

The Cube's chip can copy the picture as it leaves its video processing, just before HDMI. A
script compares the copy with what ffmpeg decodes from the same file, and works out how much of
its neighbors is mixed into each color sample.

| File | What it is |
|---|---|
| `videos/dv-p81.mkv` | 4K Dolby Vision 8.1, 23.976 fps, half a second to be repeated |
| `videos/fel-base.mkv`, `fel-enhancement.mkv` | 4K Dolby Vision 7 FEL, two seconds each: single color lines in only one of the two layers |
| `measure.py` | reads captures of `dv-p81.mkv` |
| `measure_fel.py` | reads captures of the FEL videos |
| `round_trip.py` | compares the blur with color that is enlarged and halved again |
| `bits.sh` | runs on the Cube: changes the unexplained bits of the Dolby block one at a time, and captures |
| `captures/usual.bin.gz` | one complete capture |
| `captures/bits.tar.xz` | the 30 captures of `bits.sh`, cut down to the lines that `measure.py` reads |
| `captures/fel-*.bin.gz` | the two FEL videos, without (`stock`) and with the color noise filter bypass |
| `test_measure.py` | checks `measure.py` with made-up captures |

All three videos were drawn by a script, and so was their metadata. Nothing comes from a film.

The scripts need Python 3.8 or later, numpy and ffmpeg. `ffmpeg` can also be given in the
variable `FFMPEG`.

## Without a Cube

```sh
cd tests/dv-color-blur
python3 test_measure.py videos/dv-p81.mkv
python3 measure.py videos/dv-p81.mkv captures/usual.bin.gz
python3 measure.py videos/dv-p81.mkv captures/bits.tar.xz
python3 measure_fel.py captures/fel-*.bin.gz
python3 round_trip.py
```

Expected for `usual.bin.gz`:

```text
color column                                    -3     -2     -1     +0     +1     +2     +3   finest detail kept
  should be                                 +0.000 +0.000 +0.000 +1.000 +0.000 +0.000 +0.000   100 %
usual (picture 12 of 12)
  Cb and Cr                                 +0.026 -0.066 +0.104 +0.869 +0.101 -0.067 +0.026    48 %
  up-down: a line with its own color +0.000 +0.999 +0.000, a line between two +0.000 +0.500 +0.499
```

`bits.tar.xz` gives the same sideways weights for every bit. Where a bit changes the colors, the
script says so and looks for the columns in P and T separately. Those numbers are less exact
(about 0.03).

In the `core3` captures the color is half a line too low (.25/.75). That isn't one of the bits:
the player had measured the position of this video wrong, which was fixed before
signde/Wholphin#24 was merged. It doesn't touch the sideways weights.

`measure_fel.py` shows one color line of each layer next to what ETSI GS CCM 001 asks for. The
weights sideways, mean of Cb and Cr:

| Color column | -3 | -2 | -1 | own | +1 | +2 | +3 |
|---|---|---|---|---|---|---|---|
| Enhancement layer, stock | -.083 | .081 | .557 | .871 | .557 | .081 | -.083 |
| Enhancement layer, bypass | -.130 | 0 | .603 | .990 | .603 | 0 | -.130 |
| Exact | -.129 | 0 | .603 | 1.005 | .603 | 0 | -.129 |
| Base layer, bypass | .027 | -.065 | .100 | .875 | .100 | -.065 | .027 |
| Exact | 0 | 0 | 0 | 1 | 0 | 0 | 0 |

So with the bypass the base layer has the blur of Dolby Vision 8.1. The enhancement layer has it
too, but it hardly shows: its color is already smooth after being enlarged from 1080p. Exact
enlarging followed by that blur gives the measured weights to within 0.008. Up-down the
enhancement layer is within 0.06 of exact.

`round_trip.py` finds that the 8-tap half-way filter of ETSI GS CCM 001, used once to enlarge the
color and once to halve it, comes within 0.0033 of the measured weights. That's a hint, not proof.

## The strip

The top 248 lines of `dv-p81.mkv` are the same in every picture, except to the right of column 2880.

| Lines | Columns | What's there |
|---|---|---|
| 0 to 71 | 0 to 2879 | fine detail in brightness, no color |
| 72 to 139 | 0 to 2879 | 30 tiles of 96 columns. Color changes at random from line to line, Cb and Cr in turn |
| 140 to 203 | 0 to 2879 | 4 bands of 16 lines. Color changes at random from column to column: Cb, Cr, Cb, Cr |
| 208 to 239 | 0 to 2879 | 60 flat patches of 48 columns, to recognize the format of a capture |
| all | from 2880 | moving grain, different in each of the 12 pictures: brightness, then color from 3600 |

For a capture over HDMI, the four bands are the part to read: take P and T in the middle four
lines of a band, and solve for the weights of the file's color columns. `sideways`, `codes` and
`solve` in `measure.py` do that for any source of P and T in steps of 4,096.

## On a Cube

The display has to be on and take Dolby Vision, with the output at 2160p. With the display off, the
Cube sends black, and so are the captures. We measured the same weights at 24 and at 60 Hz.

1. Repeat the videos. These give about 90 seconds each:

   ```sh
   ffmpeg -stream_loop 179 -i videos/dv-p81.mkv -c copy dv-p81.mkv
   ffmpeg -stream_loop 44 -i videos/fel-base.mkv -c copy fel-base.mkv
   ffmpeg -stream_loop 44 -i videos/fel-enhancement.mkv -c copy fel-enhancement.mkv
   ```

2. In **Fire TV AV → Picture filters**, turn on **Vertical chroma position**, **Bypass
   deinterlacing for 4K** and **Allow color noise filter bypass for 4K**, and reboot.

3. Play a video in a player that asks for the bypass. Keep menus and subtitles off the picture.
   Capture in a root shell on the Cube, with `tests/dv-black/capture.sh` copied to
   `/data/local/tmp`:

   ```sh
   sh /data/local/tmp/capture.sh blur dv
   chmod 644 /data/local/tmp/bl/*
   ```

4. Copy and read:

   ```sh
   adb pull /data/local/tmp/bl/blur.bin
   python3 measure.py videos/dv-p81.mkv blur.bin
   ```

   `measure_fel.py` needs only the capture.

`bits.sh` writes to registers of the Dolby block through the driver's own debug switches. It puts
every value back, also when it's stopped. The picture can be wrong for a few seconds at a time.
