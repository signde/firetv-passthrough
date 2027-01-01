# Experimental chroma controls on the Fire TV Cube (3rd gen)

In Fire TV AV, open **Picture filters**, choose an option and reboot. All default to off. Fire TV AV v0.2.11 requires the FEL helper and a participating player. Players can be installed or updated at any time. No package registration or root grant is required.

- **Vertical chroma position** follows the stream’s AVC or HEVC sequence parameter set (SPS). Each player checks the initialization data and can also read an SPS from the first input buffer. It does not guess from BT.2020, HDR or container tags.
- **Bypass deinterlacing for 4K** skips the deinterlacer for eligible progressive SDR and HDR10 frames. This also skips the deinterlacer’s noise reduction and deblocking. Dolby Vision already takes a separate path.
- **Allow deinterlacer bypass for 1080p** (PS7718) lets players skip the deinterlacer for progressive 1080p where it misplaces the color.
- **Allow color noise filter bypass for 4K** (PS7718) lets players switch off Fire OS’s color noise filter for their 4K video, Dolby Vision included.

The scope is progressive, unprotected 4:2:0 video. The helper skips MVC 3D, interlaced, 4:2:2 and 4:4:4 frames. It changes vertical placement only on the compressed video path.

At 1080p the deinterlacer’s 4:2:2 output keeps every pixel of brightness, but puts the color of uncompressed frames half a line too high. H.264, 8-bit HEVC, AV1, MPEG-2 and VC-1 have such frames. Without the deinterlacer their color is exact. Compressed frames (10-bit HEVC and VP9) have the right color with the deinterlacer, and without it the video layer repeats it sideways. So the helper leaves compressed 1080p frames to the deinterlacer, whatever the player asks for, and refuses a request for vertical placement at 1080p. Do not send a request for VC-1: with the deinterlacer off, its decoder stopped after a few frames.

The color noise filter is the debanding filter of the chip’s sharpening block. Fire OS switches it on for 4K only, for color only (register `0x5077`, bit 5), with the picture table it loads when the video format changes. It moves a pixel’s color toward the average of its neighbors if the difference is below about 12 of 1,023 steps. During a session that asks for it, the helper takes that bit out of the tables the driver is about to write. At the end, the next picture gives it back, unless Fire OS has loaded a newer table. If no picture is running, the helper leaves the register alone and keeps its two probes until one does, whichever app it comes from. The helper touches the register only in the driver’s picture interrupt.

## Player protocol, version 1

Fire TV AV exposes one write-only character device, `/dev/ftav_chroma`, to Android apps. Any player can implement this protocol. Connecting to `/dev/dvfel` alone does not request chroma correction. An alternative module can expose the same chroma device and allow SELinux access for getattr, open and write. Leave it absent when unsupported. Avoid installing competing hooks in the same driver.

Open `/dev/ftav_chroma` for writing with close-on-exec and no creation flag before submitting the first frame. Write all eight bytes in one call. Keep the descriptor open across seeks. Close it on decoder release, failure or a stream change before requesting a new session. If the node is unavailable or the write fails, continue normal playback. Only one session can own the helper. The kernel releases it on the last close, including process death.

| Byte offset | Value |
| --- | --- |
| 0 | Protocol version 1 |
| 1 | SPS chroma location type 0–5, or 255 if the progressive 4:2:0 SPS omits it |
| 2 | 0 for position only, 2 to request progressive bypass on non-DV, or 4 to allow the second layer on Profile 7. Add 16 to switch off the color noise filter. For 1080p only 2 |
| 3 | Reserved, must be zero |
| 4–5 | Width in pixels, unsigned little endian, even, 3200–4096, or up to 1920 for 1080p |
| 6–7 | Height in pixels, unsigned little endian, even, 240–2160, or up to 1088 for 1080p |

1080p means wider than 1280 or higher than 720 pixels. Request it only for progressive H.264, HEVC, AV1 or MPEG-2 with types 0, 1 or 255. The helper refuses types 2 to 5 there. A module without the 1080p option refuses the size, and playback continues as usual.

Ask for the color noise filter only for 4K video that is played as it was stored. Compressed streams often need the smoothing. A module that does not know the value 16 refuses the whole request with `EINVAL`: write it again without the 16 on the same descriptor. One that knows it but has the option off ignores the 16, and refuses the request with `EOPNOTSUPP` only if nothing else in it is switched on.

Only request a session for a supported stream. If no SPS can be parsed, skip the request, unless it is for the color noise filter: use type 255 then. Types 0, 1 and 255 retain stock vertical positioning. Types 2 and 3 select top, and 4 and 5 select bottom. A half-resolution enhancement layer uses its own phase derived from the base layer. For top placement the expected VD1 and half-size VD2 formatter values are `0x10300011` and `0x10310e11`.

The helper checks the firmware’s instruction sequences, installs only the probes required by a session and removes them when it ends. Only the color noise filter’s can stay until the next picture. The bypass affects the driver’s decision for an individual frame. It never changes the global `dim_cfg` parameter. The helper allows up to ten eligible session starts per five-second window across all apps. A busy session returns `EBUSY`. A full window returns `EAGAIN`. On either error, close the descriptor and continue playback without retrying on each frame. Closing a session always works, even at the limit.

Any app with access can hold the session until its last descriptor closes. The driver matches frame format and dimensions, so the request can affect another simultaneous nonsecure stream with the same geometry. If a player leaves a session open, force-stop it and restart playback.

## Verification

Run `sh tests/chroma.sh` on the host for the helper’s decisions. Run `tests/chroma-session.sh` as root on an idle test Cube with the first two options active, and with all three. For playback tests, inspect `session`, `vd1_hits`, `vd2_hits`, `bypass_hits` and `filter_hits` under `/sys/module/ftav_chroma/parameters`. The hit counts accumulate across sessions. Check the change in each count. A retained formatter value on a disabled video layer does not indicate an active correction.

For 1080p, [`tests/hd-deinterlacer`](https://github.com/signde/firetv-passthrough/tree/main/tests/hd-deinterlacer) has a test video, captures from a Cube and a script that compares every pixel. Use [en6ads’s patterns and driver notes](https://github.com/signde/firetv-passthrough/issues/11) at native 2160p. Compare the lower row with the reference during playback. Repeat after a seek and restart. Check a centred control, a Profile 7 FEL title, and a 1080p title. Confirm the session returns to zero on stop, Home and force-stop. For temporary development loads only, check for a stale device node after unloading. Fire OS can deny ueventd permission to remove it. Normal changes to the options take effect on reboot.

Thanks to en6ads for the investigation and test clips, and to v-lix, pannal and SamuriHL for the [chroma placement work](https://github.com/pannal/linux-amlogic/issues/39).
