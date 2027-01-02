# DTS-HD stereo tracks that go silent

Two samples for the DTS-HD output on the Cube 3. Both are DTS-HD MA 2.0 with a core of 364 bytes a
unit. Silence then takes only 428 bytes a unit, so one 128 KiB write of the HAL holds up to 307 units.
The output buffer used to have room for 256.

| File | What's in it | With the 8 MiB buffer |
|---|---|---|
| `silent-start.dts` | 8 s silence, then 4 beeps | the first write is rejected, and the stock packer takes over |
| `silence-later.dts` | 4 s tone, 12 s silence, then 4 beeps | rejected in the silence, and the sound stays off |

The sound is our own. `make_sample.py` writes the tracks, and needs numpy and ffmpeg:

```sh
python3 make_sample.py silent-start.dts 12 8
python3 make_sample.py silence-later.dts 20 16 4
```

`tests/run.py` sends both through the packer.

## On a Cube

The receiver has to take DTS-HD. Repeat the samples to two minutes, with a white square on every beep:

```sh
for i in 1 2 3 4 5 6 7 8 9 10; do cat silent-start.dts; done > a.dts
for i in 1 2 3 4 5 6; do cat silence-later.dts; done > b.dts
square="color=0x202020:s=1920x1080:r=24000/1001:d=120,drawbox=760:340:400:400:white:fill"
ffmpeg -f lavfi -i "$square:enable='gte(mod(t,12),8)*lt(mod(t,1),.1)'" -i a.dts -map 0 -map 1 -c:v libx264 -pix_fmt yuv420p -c:a copy silent-start.mkv
ffmpeg -f lavfi -i "$square:enable='gte(mod(t,20),16)*lt(mod(t,1),.1)'" -i b.dts -map 0 -map 1 -c:v libx264 -pix_fmt yuv420p -c:a copy silence-later.mkv
```

Play them in a player that sends DTS-HD unchanged, and read `dts.log` in the module's folder. Each
start should give `trial-started` and `transport-ready`, without `stock-fallback` or `trial-error`.
