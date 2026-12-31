# Measuring the 1080p deinterlacer bypass

Everything needed to repeat the measurements of **Allow deinterlacer bypass for 1080p** on a
rooted Cube 3 (PS7718). Nothing here goes into the module ZIP.

The Cube's chip can copy the picture as it leaves its video processing, just before HDMI. At
a 1080p output nothing is enlarged, so every pixel can be compared with the decoded file. No
capture card is needed.

| File | What it is |
|---|---|
| `videos/h264.mkv` | the test video, H.264: 1080p, 23.976 fps, 2 seconds to be repeated |
| `make_videos.py` | makes the test video for all codecs, and repeats the short one |
| `compare.py` | compares captures with the file |
| `captures/` | two of our captures, without and with the bypass |
| `pattern.py` | the pattern that the other scripts use |
| `test_compare.py` | checks `compare.py` with made-up captures |

The scripts need Python 3.8 or later, numpy and ffmpeg. `make_videos.py` lists what else it
needs. `ffmpeg` can also be given in the variable `FFMPEG`.

## Without a Cube

```sh
cd tests/hd-deinterlacer
python3 test_compare.py videos/h264.mkv
python3 compare.py videos/h264.mkv captures/h264-stock.bin.gz captures/h264-bypass.bin.gz
```

Expected:

```text
h264-stock.bin.gz (picture 8 of 48)
  brightness: 100.000 % of the pixels are the decoded value, largest difference 0 of 1,023
  color:      84.17 % of the pixels are right within rounding, average difference 2.65, largest 33
  color position: up-down 0.50 line too high, sideways right
  average delta E of color changing from line to line 3.95, changing sideways 1.13, moving grain 1.68

h264-bypass.bin.gz (picture 21 of 48)
  brightness: 100.000 % of the pixels are the decoded value, largest difference 0 of 1,023
  color:      100.00 % of the pixels are right within rounding, average difference 0.01, largest 0
  color position: up-down right, sideways right
  average delta E of color changing from line to line 0.00, changing sideways 0.00, moving grain 0.08
```

## On a Cube

1. Repeat the short video for 90 seconds, or make the videos for all codecs:

   ```sh
   python3 make_videos.py repeat videos/h264.mkv h264.mkv
   python3 make_videos.py OUT_DIR WORK_DIR
   ```

2. Install the module, turn on **Allow deinterlacer bypass for 1080p** in **Fire TV AV →
   Picture filters** and reboot. Turn **Deblocking** off there for the comparison without the
   bypass, because it changes the picture too. Copy the capture script:

   ```sh
   adb push tests/dv-black/capture.sh /data/local/tmp/
   ```

3. The Cube has to send 1080p. In Wholphin, turn on **Refresh rate switching** and
   **Resolution switching**. While the video plays, `/sys/class/display/mode` has to say
   `1080p24hz`. Let it play for a few seconds and keep menus and subtitles off the picture.

4. In a root shell on the Cube:

   ```sh
   cd /sys/module/ftav_chroma/parameters; cat session bypass_hits; sleep 3; cat bypass_hits
   sh /data/local/tmp/capture.sh h264 sdr
   chmod 644 /data/local/tmp/bl/*
   ```

   With the bypass `session` isn't 0 and `bypass_hits` goes up. Turn the option off and
   reboot, or play the video in a player without the bypass, for the comparison.

5. Copy and compare, with the video that played:

   ```sh
   adb pull /data/local/tmp/bl/h264.bin
   python3 compare.py h264.mkv h264.bin
   ```

A capture can fall between two pictures. `compare.py` then names both, and a few lines around
the cut differ. Capture again in that case.

## Results on PS7718.5826N

| Video | Bits kept | Stock: color position | Stock: correct pixels | Bypassed: color position | Bypassed: correct pixels |
|---|---|---|---|---|---|
| H.264, 8-bit | 8 of 8 | 0.50 line too high | 84 % | exact | 100 % |
| HEVC, 8-bit | 8 of 8 | 0.50 line too high | 84 % | exact | 100 % |
| HEVC, 10-bit | 10 of 10 | exact | 99 % | not bypassed | the same |
| AV1, 8-bit | 8 of 8 | 0.50 line too high | 82 % | exact | 100 % |
| AV1, 10-bit | 8 of 10, rounded | 0.50 line too high | 81 % | exact | 92 % |
| VP9, 8-bit | 8 of 8 | exact | 100 % | not bypassed | the same |
| VP9, 10-bit | 10 of 10 | exact | 99 % | not bypassed | the same |
| MPEG-2 (8-bit) | 8 of 8 | 0.50 line too high | 71 % | exact | 92 % |

"Correct pixels" is the share of color pixels within rounding. "Bits kept" is for
brightness, the same with and without the bypass. 10-bit AV1 stays below 100 % because the Cube's
decoder rounds it to 8 bits, without dithering. For MPEG-2 the decoder comes out a little different
from ffmpeg. The Cube doesn't offer 10-bit H.264, so a server converts that video first, and the
comparison with the file doesn't apply.
