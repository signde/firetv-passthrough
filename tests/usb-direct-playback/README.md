# Checking what a USB DAC gets

Records what Fire OS's USB driver sends to a USB DAC on a rooted Cube 3 and compares it with the source, sample by
sample. For [direct USB DAC output](../../README.md#direct-usb-dac-output). Nothing here goes into the module ZIP.

| File | What it is |
|---|---|
| `make_tracks.py` | makes the test tracks: quiet noise with every sample known |
| `usbplay.c` | plays a track through OpenSL ES, the way an app does |
| `record.sh`, `record.js` | run on the Cube: play the tracks and record what the driver sends |
| `compare.py` | compares the recordings with the tracks |
| `watch.sh` | runs on the Cube while any app plays: format, rate and dropouts. It only reads |
| `unplug.sh` | runs on the Cube while you unplug the DAC and plug it in: where the sound goes. It only reads |
| `test_compare.py` | a test of `compare.py` with made-up recordings, right and wrong ones |

You need Python 3 with NumPy, the Android NDK, and a Cube 3 on PS7718.5826N with **Direct USB DAC output** on and a
stereo DAC connected.

**Take your headphones out and turn the amplifier down first.** The tracks are quiet noise (-90 to -60 dBFS), but
they are played at full volume.

1. Make the tracks, build the player and copy everything:

   ```sh
   python3 tests/usb-direct-playback/make_tracks.py tracks
   $NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/armv7a-linux-androideabi28-clang -O2 \
     -o usbplay tests/usb-direct-playback/usbplay.c -lOpenSLES
   adb shell mkdir -p /data/local/tmp/usb-direct
   adb push usbplay tracks/. tests/usb-direct-playback/*.sh tests/usb-direct-playback/record.js /data/local/tmp/usb-direct/
   adb shell chmod 755 /data/local/tmp/usb-direct/usbplay
   ```

2. Stop all playback, then record. `on` tests the volume control; `record.sh` lists the other tests:

   ```sh
   adb shell "su -c 'sh /data/local/tmp/usb-direct/record.sh test1 on'"
   adb pull /data/local/tmp/usb-direct/test1
   ```

3. Compare:

   ```sh
   python3 tests/usb-direct-playback/compare.py test1 tracks
   ```

At 30 of 30 every sample must be the same. Below that, each must be the track's times one volume, to the rounding
(32-bit) or the dither (24- and 16-bit). `on`, `high` and `line` need a DAC with 32-bit at 44.1 kHz and 24-bit packed at
48 kHz, `high` also one with 192 kHz. `small` makes such a DAC look as if it lacked those formats.

To see whether music plays direct and without dropouts, start `watch.sh` with a number of seconds and play something in any
app. It shows the rate and format, and how often the DAC ran dry:

```sh
adb shell "su -c 'sh /data/local/tmp/usb-direct/watch.sh 300'"
```

Remove it all with `adb shell "su -c 'rm -r /data/local/tmp/usb-direct'"`.
