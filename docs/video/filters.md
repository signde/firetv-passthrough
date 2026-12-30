# Picture filters

**Cube 3 · [FEL firmware](../start/firmware.md)** · Fire OS defaults · Restart playback

On Cube 3, open **Fire TV AV → Picture filters**. These choices affect
players that use the Cube’s Amlogic video processing. The module leaves each
filter alone until you change it. **Restore picture defaults** resets all six
picture options. Restart playback for the four filters below. Reboot if you
changed either of the two [4K chroma options](chroma.md).

| Filter | Fire OS default on PS7718.5826N | What to look for |
| --- | --- | --- |
| Deblocking | On | Reduces block artifacts. Restart playback after turning it off. |
| Temporal noise filter | Off | Reduces noise across frames. Restart playback after changing it. |
| Sharpening | Off | Boosts fine edges when the Cube upscales video. |
| Edge smoothing | On | Reduces jagged edges and ringing when the Cube upscales video. |

Try a 720p or 1080p video with 4K output to compare the scaler settings.
Changes can be subtle. The app checks the two noise filter parameters and
shows saved choices for the scaler. Fire OS can reprogram the scaler when
the video mode changes. The module reapplies your changes at startup and
doesn't continually rewrite them during playback.

Thanks to [en6ads](https://xdaforums.com/posts/90854014/) for identifying and
testing these controls in Wholphin.

[ADB commands](../reference/adb.md#temporary-noise-filter-tests)
