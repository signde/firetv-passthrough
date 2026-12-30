# Kodi FEL

Install [Kodi FEL](https://github.com/signde/xbmc/releases) on a [supported Cube](../start/firmware.md). Use [Dolby Vision FEL](../video/fel.md) for Profile 7 remuxes. For optional [4K chroma corrections](../video/chroma.md), use 22.0 RC2 experimental.3 or later.

## Audio settings

On Cube 3, merge these entries into the `<audio>` section of
`/sdcard/Android/data/org.xbmc.kodi.fel/files/.kodi/userdata/advancedsettings.xml`
and restart Kodi FEL.

```xml
<advancedsettings>
  <audio>
    <superviseaudiodelay>true</superviseaudiodelay>
    <allowmultichannelfloat>true</allowmultichannelfloat>
  </audio>
</advancedsettings>
```

Select **AudioTrack (IEC), Kodi IEC packer** for passthrough. Starting with
v0.2.8 on supported Cube 3 firmware, Fire TV AV corrects the position reported during Dolby Digital and
Dolby Digital Plus IEC playback so delay supervision can recover after seeks
and pauses. DTS core uses the original position. Multichannel float enables
higher-precision PCM. Start with zero player audio offset when checking TrueHD
sync. Recheck passthrough settings after restoring a Kodi backup.
