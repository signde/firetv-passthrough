# Video troubleshooting

## Check FEL playback

1. Verify that your [firmware](../start/firmware.md) supports FEL and that [FEL status](index.md#check-module-status) begins with `READY`.
2. Use a [compatible player](../players/index.md) and a display that supports Dolby Vision. Check the HDMI path through any receiver or switch.
3. Play the original Profile 7 FEL file. On the red V3 FEL diagnostic, look for lighter FEL lettering against the red background. See [unsupported samples](limitations.md) before testing other patterns.

## A switch is unavailable

Check [feature compatibility](../start/features.md). Some settings require the exact PS7718.5826N build. For [4K chroma](../video/chroma.md), leave the FEL helper enabled, reboot and use a compatible player.

## The picture shifts or subtitles disappear

Check [Restore DV levels](../video/levels.md). Turn off **Auto level 5 for cropped video** if the display shifts the image. Keep the menu and subtitle clearing options enabled when testing black bars.
