# Measuring the AV1 bit depth

Everything needed to repeat the measurements of **Full AV1 bit depth** on a rooted Cube 3
(PS7718). Nothing here goes into the module ZIP.

The Cube's chip can copy the picture as it leaves its video processing, just before HDMI. At a
1080p output nothing is enlarged, so every pixel can be compared with the decoded file. No
capture card is needed.

| File | What it is |
|---|---|
| `videos/av1-10.mkv` | the test video: 1080p, AV1 with 10 bits, 23.976 fps, 2 seconds to be repeated |
| `captures/` | two of our captures, with the option off and on |
| `../hd-deinterlacer/compare.py` | compares captures with the file |
| `make_more_videos.py`, `grain.py` | a video with separate film grain and one with 60 fps, and the script that reads the grain |
| `Tex.java`, `compare_window.py` | decode AV1 as an app does that draws it into its own window, and check the result |

The scripts in `../hd-deinterlacer` belong to the test of the 1080p deinterlacer bypass. Python 3.8
or later, numpy and ffmpeg are needed, and for new videos what `make_videos.py` lists there.
`ffmpeg` can also be given in the variable `FFMPEG`.

## Without a Cube

```sh
cd tests/av1-depth
python3 ../hd-deinterlacer/test_compare.py videos/av1-10.mkv
python3 ../hd-deinterlacer/compare.py videos/av1-10.mkv captures/stock.bin.gz captures/option-on.bin.gz
```

Expected:

```text
stock.bin.gz (picture 1 of 48)
  brightness: 73.848 % of the pixels are the decoded value, largest difference 2 of 1,023
  color:      80.67 % of the pixels are right within rounding, average difference 2.74, largest 35
  color position: up-down 0.50 line too high, sideways right
  average delta E of color changing from line to line 3.96, changing sideways 1.26, moving grain 1.77

option-on.bin.gz (picture 43 of 48)
  brightness: 100.000 % of the pixels are the decoded value, largest difference 0 of 1,023
  color:      99.19 % of the pixels are right within rounding, average difference 0.07, largest 1
  color position: up-down right, sideways right
  average delta E of color changing from line to line 0.01, changing sideways 0.09, moving grain 0.18
```

## On a Cube

1. Repeat the short video for 90 seconds. The other two have to be made:

   ```sh
   python3 ../hd-deinterlacer/make_videos.py repeat videos/av1-10.mkv av1-10.mkv
   python3 make_more_videos.py OUT_DIR WORK_DIR
   ```

2. Install the module, turn on **Full AV1 bit depth** and copy the capture script:

   ```sh
   adb push tests/dv-black/capture.sh /data/local/tmp/
   ```

3. The Cube has to send 1080p. In Wholphin, turn on **Refresh rate switching** and **Resolution
   switching**. Keep menus and subtitles off the picture.

4. While the video plays, in a root shell on the Cube:

   ```sh
   grep . /sys/module/ftav_av1/parameters/*; grep vdec-map /sys/class/vfm/map
   sh /data/local/tmp/capture.sh on sdr
   chmod 644 /data/local/tmp/bl/*
   ```

   `changed` counts the decoder starts that the option changed, `left` those of app windows. The
   map says `v4lvideo` for the TV layer and `ionvideo` for the way app windows get their video.
   Turn the option off in the app and start the video again for the comparison.

5. Copy and compare:

   ```sh
   adb pull /data/local/tmp/bl/on.bin
   python3 ../hd-deinterlacer/compare.py av1-10.mkv on.bin
   python3 grain.py av1-10-grain.mkv grain.bin
   ```

   Fire OS adds the grain twice: `grain.py` then finds the right grain and other noise as strong as
   that on top. With the option on nothing is on top, and 100 % of the pixels are exact.

## App windows

`Tex.java` decodes a clip into a texture and saves what the app gets for one picture:

```sh
ffmpeg -i av1-10.mkv -c copy -frames:v 72 clip.ivf
javac --release 17 -cp ANDROID_JAR Tex.java && d8 --min-api 28 --lib ANDROID_JAR Tex*.class
adb push clip.ivf classes.dex /data/local/tmp/
adb shell su -c 'CLASSPATH=/data/local/tmp/classes.dex app_process /system/bin Tex /data/local/tmp/clip.ivf /data/local/tmp/window.rgba 40'
adb pull /data/local/tmp/window.rgba
python3 compare_window.py clip.ivf 40 window.rgba
```

It has to keep 95 % of the finest detail, with the option off and on. If the driver is switched to the
compressed pictures for everything (`double_write_mode` 3), only 3 % is left. That's why the option
leaves app windows alone.
