# Measuring the Dolby Vision brightness correction

Everything needed to repeat the measurements of **Correct Dolby Vision brightness** on a
rooted Cube 3 (PS7718). Nothing here goes into the module ZIP.

The Cube's chip can copy the picture as it leaves its video processing, just before HDMI.
A test video shows 120 patches with known values; a script compares the copy with them.
No capture card or light meter is needed.

| File | What it is |
|---|---|
| `videos/dv-p81.mkv`, `hdr10.mkv`, `sdr.mkv` | the test videos: 4K, 23.976 fps, 60 s, the same patches in Dolby Vision 8.1, HDR10 and SDR |
| `patches.json` | the value of every patch |
| `capture.sh` | runs on the Cube and copies the top of the picture to a file |
| `vdinraw/` | helper that `capture.sh` needs for HDR10 only |
| `compare.py` | Dolby Vision: the error with the correction off and on, side by side |
| `decode.py` | one capture in detail, for all three formats |
| `captures/` | our captures, to try the scripts without a Cube |
| `make_videos.py`, `test_decode.py` | how the videos were made; a test of `decode.py` with made-up captures |

The scripts need Python 3 and numpy.

## Without a Cube

```sh
cd tests/dv-black
python3 compare.py patches.json captures/dv-off.bin.gz captures/dv-on.bin.gz
python3 decode.py hdr10 patches.json captures/hdr10-after-dv.bin.gz
python3 decode.py sdr patches.json captures/sdr-after-dv.bin.gz
python3 test_decode.py patches.json
```

## On a Cube

The display has to take Dolby Vision, with the output at 2160p. Keep menus and subtitles
off the picture while capturing.

1. Install the module, turn on **Correct Dolby Vision brightness** in **Fire TV AV**, and
   copy the script:

   ```sh
   adb push tests/dv-black/capture.sh /data/local/tmp/
   ```

2. Play `videos/dv-p81.mkv` in a player that supports Dolby Vision 8.1 in MKV. We used
   Wholphin with Jellyfin. Check that the Cube sends display-led Dolby Vision:

   ```sh
   adb shell su -c 'cat /sys/class/amhdmitx/amhdmitx0/hdmi_hdr_status'
   ```

   It has to say `DolbyVision-Std`.

3. While it plays, capture with the correction off and on. Each capture takes about two
   seconds. Run this in a root shell on the Cube (`adb shell`, then `su`):

   ```sh
   p=/sys/module/ftav_dvblack/parameters
   echo N > $p/enabled; sleep 1; sh /data/local/tmp/capture.sh off dv
   echo Y > $p/enabled; sleep 1; sh /data/local/tmp/capture.sh on dv
   chmod 644 /data/local/tmp/bl/*
   ```

   The switch in the app does the same as `enabled`.

4. Copy and compare:

   ```sh
   adb pull /data/local/tmp/bl/off.bin
   adb pull /data/local/tmp/bl/on.bin
   python3 compare.py patches.json off.bin on.bin
   ```

   Expected, in steps of 4,096 (I is the brightness) and as visible error (dE-ITP):

   | | I near black | I greys | I colours | top | dE all | dE worst |
   |---|---|---|---|---|---|---|
   | off | -2.83 | -2.51 | -2.90 | -10.0 | 0.68 | 1.83 |
   | on | +0.10 | +0.52 | +0.10 | -5.0 | 0.39 | 1.10 |

   `top` is only the highest code, 10,000 nits.

### SDR and HDR10 stay exact

Play `sdr.mkv` and then `hdr10.mkv` after Dolby Vision, with the correction on:

```sh
sh /data/local/tmp/capture.sh sdr sdr
sh /data/local/tmp/capture.sh hdr10 hdr10
```

`python3 decode.py sdr patches.json sdr.bin` and `python3 decode.py hdr10 patches.json hdr10.bin`
both have to end with `RESULT: exact, every value as in the file`.

For HDR10 the capture would be converted to SDR, so `capture.sh` loads a small helper for
the moment of the capture. The picture on the display doesn't change. Build it like the
other kernel helpers in `tools/build-video.sh`, with `M=/module-src/tests/dv-black/vdinraw`, and
put it next to `capture.sh` as `ftav_vdinraw-ps7718.ko`.

### Streaming apps

Protected video isn't captured. While a Dolby Vision title plays, read the helper's
counter twice, three seconds apart:

```sh
p=/sys/module/ftav_dvblack/parameters; cat $p/done; sleep 3; cat $p/done
```

At 24 frames per second it goes up by about 72: every picture is corrected. We saw this in
Netflix and Disney+ (sent at 60 Hz) and in Apple TV (sent at 24 Hz).

### After a reboot

With the switch on, reboot. `ls /sys/module/ftav_dvblack` has to find the helper about 20
seconds after the start.

## Making the videos again

```sh
python3 make_videos.py OUT_DIR WORK_DIR
```

The script lists what it needs. It stores the picture without loss and checks that every
patch decodes to exactly its value.
