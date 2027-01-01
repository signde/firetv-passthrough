# Measuring the DVD color conversion

Everything needed to repeat the measurement of **Correct DVD colors** on a rooted Cube 3
(PS7718). Nothing here goes into the module ZIP.

The Cube's chip can copy the picture as it leaves its video processing, just before HDMI. A
script compares 24 flat patches in the copy with what ffmpeg decodes from the same file. No
capture card is needed.

| File | What it is |
|---|---|
| `videos/ntsc-480p24.mkv` | 720x480, H.264, 23.976 fps, labeled as NTSC DVD, one second to be repeated |
| `videos/pal-576p25.mkv` | 720x576, HEVC, 25 fps, labeled as PAL DVD, one second to be repeated |
| `compare.py` | compares captures with the file |
| `captures/` | four of our captures, with the option off and on |
| `test_compare.py` | checks `compare.py` with made-up captures and published Delta E values |

The scripts need Python 3.8 or later, numpy and ffmpeg. `ffmpeg` can also be given in the
variable `FFMPEG`.

## Without a Cube

```sh
cd tests/dvd-color
python3 test_compare.py videos/ntsc-480p24.mkv videos/pal-576p25.mkv
python3 compare.py videos/ntsc-480p24.mkv captures/ntsc-off.bin.gz captures/ntsc-on.bin.gz
python3 compare.py videos/pal-576p25.mkv captures/pal-off.bin.gz captures/pal-on.bin.gz
```

Expected:

```text
ntsc-off.bin.gz (1080p output)
  not converted: the values of the DVD; off from BT.709 by at most 84.9 of 1023
  Delta E: average 2.3, largest 9.0

ntsc-on.bin.gz (1080p output)
  converted to BT.709; off from BT.709 by at most 0.9 of 1023
  Delta E: average 0.8, largest 2.3

pal-off.bin.gz (1080p output)
  not converted: the values of the DVD; off from BT.709 by at most 84.9 of 1023
  Delta E: average 2.4, largest 9.9

pal-on.bin.gz (1080p output)
  converted to BT.709; off from BT.709 by at most 0.9 of 1023
  Delta E: average 0.4, largest 1.0
```

## On a Cube

1. Repeat the short video for 90 seconds:

   ```sh
   ffmpeg -stream_loop 89 -i videos/ntsc-480p24.mkv -c copy ntsc.mkv
   ```

2. Install the module and copy the capture script:

   ```sh
   adb push tests/dv-black/capture.sh /data/local/tmp/
   ```

3. Play the video full screen, at a 1080p or 2160p output. Keep menus and subtitles off the
   picture.

4. In a root shell on the Cube, with the option off and then on. It follows the switch while the
   video plays:

   ```sh
   cat /sys/module/ftav_dvdcolor/parameters/active
   sh /data/local/tmp/capture.sh ntsc-on sdr
   chmod 644 /data/local/tmp/bl/*
   ```

   `active` is `Y` while the conversion is in.

5. Copy and compare:

   ```sh
   adb pull /data/local/tmp/bl/ntsc-on.bin
   python3 compare.py videos/ntsc-480p24.mkv ntsc-on.bin
   ```
