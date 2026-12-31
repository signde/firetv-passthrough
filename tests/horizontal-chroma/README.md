# Measuring the horizontal chroma position

Everything needed to repeat the HDR10 measurement of **Horizontal chroma position** on a rooted
Cube 3 (PS7718). Nothing here goes into the module ZIP.

The Cube's chip can copy the picture as it leaves its video processing, just before HDMI. A
script compares the copy, pixel by pixel, with what ffmpeg decodes from the same file. No
capture card is needed.

| File | What it is |
|---|---|
| `videos/hdr10.mkv` | the test video: 4K HDR10, HEVC, 23.976 fps, half a second to be repeated |
| `compare.py` | compares captures with the file |
| `captures/` | two of our captures, with the option off and on |
| `test_compare.py` | checks `compare.py` with made-up captures |

The scripts need Python 3.8 or later, numpy and ffmpeg. `ffmpeg` can also be given in the
variable `FFMPEG`.

## Without a Cube

```sh
cd tests/horizontal-chroma
python3 test_compare.py videos/hdr10.mkv
python3 compare.py videos/hdr10.mkv captures/option-off.bin.gz captures/option-on.bin.gz
```

Expected:

```text
option-off.bin.gz (picture 7 of 12)
  brightness: 100.000 % of the pixels are the decoded value
  color position: up-down right, sideways 0.51 pixel too far right
  left pixel:   1.00 of its own color sample, 0.00 of the next one to the right
  right pixel:  1.00 of its own color sample, 0.00 of the next one to the right

option-on.bin.gz (picture 10 of 12)
  brightness: 100.000 % of the pixels are the decoded value
  color position: up-down right, sideways right
  left pixel:   1.00 of its own color sample, 0.00 of the next one to the right
  right pixel:  0.47 of its own color sample, 0.47 of the next one to the right
```

A pixel on the right of a pair should be half its own color sample and half the next one. With
the option off it is a copy of the left pixel. The chip's blend gives 0.47 of each, not quite 0.50.

## On a Cube

1. Repeat the short video for 90 seconds:

   ```sh
   ffmpeg -stream_loop 179 -i videos/hdr10.mkv -c copy hdr10.mkv
   ```

   We captured from a longer version of the same video. This file holds its first 12 pictures.

2. Install the module. In **Fire TV AV → Picture filters**, turn on **Bypass deinterlacing for
   4K** and **Horizontal chroma position**. Build the helper in `tests/dv-black/vdinraw` (see
   `tests/dv-black/README.md`) and copy it with the capture script:

   ```sh
   adb push tests/dv-black/capture.sh ftav_vdinraw-ps7718.ko /data/local/tmp/
   ```

3. Play the video in Wholphin with its deinterlacer bypass for 4K on. The output has to be 2160p
   in HDR10. Keep menus and subtitles off the picture.

4. In a root shell on the Cube:

   ```sh
   cat /sys/module/ftav_hchroma/parameters/blended
   sh /data/local/tmp/capture.sh on hdr10
   chmod 644 /data/local/tmp/bl/*
   ```

   `blended` goes up when a video starts that the option corrects. During Dolby Vision `dolby`
   goes up instead, and the driver's setting stays. For the comparison, turn the option off in the
   app and start the video again.

5. Copy and compare:

   ```sh
   adb pull /data/local/tmp/bl/on.bin
   python3 compare.py hdr10.mkv on.bin
   ```

The other rows of the results come from longer videos in AV1 and Dolby Vision that aren't included
here. `compare.py` reads HDR10 only.
