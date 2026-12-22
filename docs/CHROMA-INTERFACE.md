# Experimental chroma controls on the Fire TV Cube (3rd gen)

In Fire TV AV, open **Picture filters**, choose either option and reboot. Both default to off. Fire TV AV v0.2.11 requires the FEL helper and a participating player. Players can be installed or updated at any time. No package registration or root grant is required.

- **Vertical chroma position** follows the stream’s AVC or HEVC sequence parameter set (SPS). Each player checks the initialization data and can also read an SPS from the first input buffer. It does not guess from BT.2020, HDR or container tags.
- **Bypass deinterlacing for 4K** skips the deinterlacer for eligible progressive SDR and HDR10 frames. This also skips the deinterlacer’s noise reduction and deblocking. Dolby Vision already takes a separate path.

The scope is progressive, unprotected 4:2:0 video. The helper skips MVC 3D, interlaced, 4:2:2 and 4:4:4 frames. It changes vertical placement only on the compressed video path. The 1080p AVC and HEVC tests showed 4:2:2 output from the deinterlacer. They did not establish whether its placement was correct. The helper leaves 1080p alone.

## Player protocol, version 1

Fire TV AV exposes one write-only character device, `/dev/ftav_chroma`, to Android apps. Any player can implement this protocol. Connecting to `/dev/dvfel` alone does not request chroma correction. An alternative module can expose the same chroma device and allow SELinux access for getattr, open and write. Leave it absent when unsupported. Avoid installing competing hooks in the same driver.

Open `/dev/ftav_chroma` for writing with close-on-exec and no creation flag before submitting the first frame. Write all eight bytes in one call. Keep the descriptor open across seeks. Close it on decoder release, failure or a stream change before requesting a new session. If the node is unavailable or the write fails, continue normal playback. Only one session can own the helper. The kernel releases it on the last close, including process death.

| Byte offset | Value |
| --- | --- |
| 0 | Protocol version 1 |
| 1 | SPS chroma location type 0–5, or 255 if the progressive 4:2:0 SPS omits it |
| 2 | 0 for position only, 2 to request progressive bypass on non-DV, or 4 to allow the second layer on Profile 7 |
| 3 | Reserved, must be zero |
| 4–5 | Width in pixels, unsigned little endian, even, 3200–4096 |
| 6–7 | Height in pixels, unsigned little endian, even, 240–2160 |

Only request a session for a supported stream. If no SPS can be parsed, skip the request. Types 0, 1 and 255 retain stock vertical positioning. Types 2 and 3 select top, and 4 and 5 select bottom. A half-resolution enhancement layer uses its own phase derived from the base layer. For top placement the expected VD1 and half-size VD2 formatter values are `0x10300011` and `0x10310e11`.

The helper checks the firmware’s instruction sequences, installs only the probes required by a session and removes them when it ends. The bypass affects the driver’s decision for an individual frame. It never changes the global `dim_cfg` parameter. The helper allows up to ten eligible session starts per five-second window across all apps. A busy session returns `EBUSY`. A full window returns `EAGAIN`. On either error, close the descriptor and continue playback without retrying on each frame. Closing a session always works, even at the limit.

Any app with access can hold the session until its last descriptor closes. The driver matches frame format and dimensions, so the request can affect another simultaneous nonsecure stream with the same geometry. If a player leaves a session open, force-stop it and restart playback.

## Verification

Run `tests/chroma-session.sh` as root on an idle test Cube with both options active. For playback tests, inspect `session`, `vd1_hits`, `vd2_hits` and `bypass_hits` under `/sys/module/ftav_chroma/parameters`. The hit counts accumulate across sessions. Check the change in each count. A retained formatter value on a disabled video layer does not indicate an active correction.

Use [en6ads’s patterns and driver notes](https://github.com/signde/firetv-passthrough/issues/11) at native 2160p. Compare the lower row with the reference during playback. Repeat after a seek and restart. Check a centred control, a Profile 7 FEL title, and a 1080p title. Confirm the session returns to zero on stop, Home and force-stop. For temporary development loads only, check for a stale device node after unloading. Fire OS can deny ueventd permission to remove it. Normal changes to the options take effect on reboot.

Thanks to en6ads for the investigation and test clips, and to v-lix, pannal and SamuriHL for the [chroma placement work](https://github.com/pannal/linux-amlogic/issues/39).
