# Mono movie tracks

**Cube 3** · Left and right by default · Restart the player

Requires [native-rate PCM](native-rate-pcm.md) and the [companion](companion.md).

To send dialogue to the center speaker, open **Fire TV AV → Mono movie tracks**
and choose **Center**. Restart the player app. When the player marks a mono
track as movie audio, the companion sends 5.1 PCM over HDMI with only the
center channel carrying sound. Music and other mono tracks stay in stereo.
The companion also keeps stereo for Bluetooth, USB and wired headphones.

Choose **Left and right** to restore the default.

[ADB commands](../reference/adb.md#mono-movie-tracks)
