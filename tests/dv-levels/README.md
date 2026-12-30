# Checking the Dolby Vision levels

Everything needed to repeat the measurements of **Restore DV levels** on a rooted Cube 3
(PS7718). Nothing here goes into the module ZIP.

A small recorder keeps a copy of the metadata of every picture, as the driver gives it to
the chip for HDMI. A script compares it with the film's own: which levels arrive, whether
they are unchanged, and whether they are on the right picture.

| File | What it is |
|---|---|
| `videos/cm40.mkv`, `cm29.mkv` | test videos: 4K, 23.976 fps, 21 s, with other values in every level of every picture |
| `videos/cropped-no-bars.mkv`, `cropped-old-bars.mkv` | the same at 3840x1600. Level 5 is 0, or still that of the uncropped film |
| `recorder/`, `record.sh` | the recorder, and the script that runs it on the Cube |
| `compare.py` | compares a recording with the film |
| `recordings/` | our recordings, to try the script without a Cube |
| `make_videos.py`, `test_compare.py` | how the videos were made; a test of `compare.py` with made-up recordings |

The scripts need Python 3, numpy and [dovi_tool](https://github.com/quietvoid/dovi_tool).

## Without a Cube

```sh
cd tests/dv-levels
python3 test_compare.py
python3 compare.py recordings/cm40-off.bin.gz videos/cm40.mkv
python3 compare.py recordings/cm40-on.bin.gz videos/cm40.mkv
python3 compare.py recordings/cm29-off.bin.gz videos/cm29.mkv
python3 compare.py recordings/cropped-no-bars.bin.gz videos/cropped-no-bars.mkv
python3 compare.py recordings/cropped-old-bars.bin.gz videos/cropped-old-bars.mkv
```

`off` is what Fire OS sends. With **Restore DV levels** every level is `same` on every
picture, apart from level 6, which has its own option.

## On a Cube

The display has to take Dolby Vision, with the output at 2160p.

1. Build the recorder like the other kernel helpers in `tools/build-video.sh`, with
   `M=/module-src/tests/dv-levels/recorder`, and name it `ftav_dvrec-ps7718.ko`. Copy it
   and the script:

   ```sh
   adb push ftav_dvrec-ps7718.ko tests/dv-levels/record.sh /data/local/tmp/
   ```

2. Play a video in a player that supports Dolby Vision 8.1 in MKV. We used Wholphin with
   Jellyfin. Record while it plays, in a root shell on the Cube (`adb shell`, then `su`):

   ```sh
   sh /data/local/tmp/record.sh cm40 15
   ```

   It has to say `DolbyVision-Std`. The recorder is taken out again at the end. It holds
   6,000 pictures, about four minutes.

3. Copy and compare:

   ```sh
   adb pull /data/local/tmp/dvlevels/cm40.bin
   python3 compare.py cm40.bin videos/cm40.mkv
   ```

It works with any Dolby Vision film too. The script finds where playing started, so start
recording first and play without seeking.

### Level 5 with menus and subtitles

This needs a player that reports them (`docs/DV-LEVELS-INTERFACE.md`) and a film with black
bars in level 5. Start a recording, play the film from the beginning, and open the controls
or let a subtitle appear. The end of the output lists level 5 as it was sent. It has to be
zero while something is on screen, and the film's own otherwise. A picture on which it
changes is there twice.

The helper's own counters show it live:

```sh
cd /sys/module/ftav_dvlevels/parameters; grep . shown done bars_sent rebuilt
```

`shown` is 4 when a player reports nothing on screen, plus 1 for a menu and 2 for a
subtitle. It is 0 when no player reports. `bars_sent` stands still while level 5 is zero.

### Cropped video

`cropped-no-bars.mkv` has to get 280 lines above and below from the second picture on.
`cropped-old-bars.mkv` gets 560 for about the first second and 280 after that.

## Making the videos again

```sh
python3 make_videos.py OUT_DIR WORK_DIR
```

It needs ffmpeg with libx265, dovi_tool and mkvmerge.
