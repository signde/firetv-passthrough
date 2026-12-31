# Measuring the 4K color noise filter bypass

Everything needed to repeat the HDR10 measurement of **Allow color noise filter bypass for 4K** on
a rooted Cube 3 (PS7718). Nothing here goes into the module ZIP.

The Cube's chip can copy the picture as it leaves its video processing, just before HDMI. A
script compares the copy, pixel by pixel, with what ffmpeg decodes from the same file. No
capture card is needed.

| File | What it is |
|---|---|
| `videos/hdr10.mkv` | the test video: 4K HDR10, HEVC, 23.976 fps, half a second to be repeated |
| `compare.py` | compares captures with the file |
| `captures/` | two of our captures, without and with the bypass |
| `test_compare.py` | checks `compare.py` with made-up captures |

The scripts need Python 3.8 or later, numpy and ffmpeg. `ffmpeg` can also be given in the
variable `FFMPEG`.

## Without a Cube

```sh
cd tests/color-noise-filter
python3 test_compare.py videos/hdr10.mkv
python3 compare.py videos/hdr10.mkv captures/stock.bin.gz captures/bypass.bin.gz
```

Expected:

```text
stock.bin.gz (picture 3 of 12)
  brightness: 100.000 % of the pixels are the decoded value
  color grain: 42.4 % of the samples are right within rounding, average difference 1.89 of 1,023 steps, largest 5
  strength of the color grain: 93 %

bypass.bin.gz (picture 11 of 12)
  brightness: 100.000 % of the pixels are the decoded value
  color grain: 100.0 % of the samples are right within rounding, average difference 0.00 of 1,023 steps, largest 0
  strength of the color grain: 100 %
```

The filter moves a sample toward its neighbors, here by up to 5 steps.

## On a Cube

1. Repeat the short video for 90 seconds:

   ```sh
   ffmpeg -stream_loop 179 -i videos/hdr10.mkv -c copy hdr10.mkv
   ```

2. Install the module. In **Fire TV AV → Picture filters**, turn on **Vertical chroma position**,
   **Bypass deinterlacing for 4K** and **Allow color noise filter bypass for 4K**, and reboot. The
   first two put every color sample on its own pixel, which is what the script compares. Build the
   helper in `tests/dv-black/vdinraw` (see `tests/dv-black/README.md`) and copy it with the capture
   script:

   ```sh
   adb push tests/dv-black/capture.sh ftav_vdinraw-ps7718.ko /data/local/tmp/
   ```

3. Play the video in a player that asks for the bypass. The output has to be 2160p in HDR10. Keep
   menus and subtitles off the picture.

4. In a root shell on the Cube:

   ```sh
   cat /sys/module/ftav_chroma/parameters/filter_hits
   sh /data/local/tmp/capture.sh bypass hdr10
   chmod 644 /data/local/tmp/bl/*
   ```

   `filter_hits` goes up when the video starts. For the comparison, play the video with the
   option off, or in a player that doesn't ask for it.

5. Copy and compare:

   ```sh
   adb pull /data/local/tmp/bl/bypass.bin
   python3 compare.py hdr10.mkv bypass.bin
   ```

   A capture can fall between two pictures. Then a few lines differ in brightness, and the script
   names both pictures. Take another one.
