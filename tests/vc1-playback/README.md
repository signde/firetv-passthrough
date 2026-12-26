# Checking that VC-1 plays smoothly

Finds pictures of a VC-1 film that a rooted Cube 3 did not show, and pictures that stayed on
too long. Nothing here goes into the module ZIP.

| File | What it is |
|---|---|
| `record.sh` | runs on the Cube and notes when each picture is shown. It only reads |
| `pictures.py` | compares that with the film: lists the pictures that were not shown |
| `test_pictures.py` | a test of `pictures.py` with a made-up film |

There is no test video here: ours come from commercial discs. Any VC-1 Blu-ray remux works, if it
is progressive and in MKV. `ffprobe` shows `vc1` and `progressive` for it. Pick one that starts
with a black or still picture if you can. Those often start with skipped pictures, which is
where the decoder goes wrong without a frame rate.

You need Python 3 and ffprobe.

1. Turn on **Enable VC-1 decoder** in **Fire TV AV** and reboot. Copy the script:

   ```sh
   adb push tests/vc1-playback/record.sh /data/local/tmp/
   ```

2. Play the film from the start, with refresh rate switching on so that the output is 24 Hz.
   Wait ten seconds, then record five minutes. Do not pause or skip meanwhile:

   ```sh
   adb shell su -c 'sh /data/local/tmp/record.sh 300'
   adb pull /data/local/tmp/ftav-vc1.txt
   ```

   `frame dur` at the end is the length of a picture the driver works with. 4004 is right for
   23.976 pictures per second.

3. Compare:

   ```sh
   python3 tests/vc1-playback/pictures.py FILM.mkv ftav-vc1.txt
   ```

Skipped pictures are never shown: the one before them stays on. Others may be missing one at a
time among skipped pictures, where the image stands still. Four in a row with one picture staying
on for five is a pause you can see.
