# 4K chroma corrections

**Cube 3 · [FEL firmware](../start/firmware.md)** · Off by default · Reboot to apply

These options require Fire TV AV v0.2.11 or later on a Cube 3 with
[FEL support](../start/firmware.md). Leave the FEL helper enabled even for HDR10
and SDR. The chroma helper uses the same access permissions.

The new 1080p and 4K color noise filter bypasses require Fire TV AV v0.4.0
and a compatible player such as Wholphin FEL v1.1.2-fel.9 on PS7718.5826N.

## Compatible players

Player support starts with [Wholphin FEL v1.1.2-fel.7](https://github.com/signde/Wholphin/releases),
[Felo v0.3.0](https://github.com/signde/silo-android/releases),
[Kodi FEL 22.0 RC2 experimental.3](https://github.com/signde/xbmc/releases)
and [VLC FEL v0.1.2](https://github.com/signde/vlc-fel-android/releases).

## Setup

All options default to off. Choose the options you want in **Picture filters**
and reboot the Cube. Any player that implements the [chroma interface](../CHROMA-INTERFACE.md)
can use it without root or registration. You can install a compatible player
later without another reboot. FEL support alone does not enable these corrections.

- **Vertical chroma position** follows the location specified in the video
  stream. This includes the enhancement layer during Profile 7 FEL playback.
- **Bypass deinterlacing for 4K** preserves fine color detail in progressive
  SDR and HDR10 video. It also skips the deinterlacer’s noise reduction and
  deblocking. Dolby Vision already bypasses that processing.
- **Allow deinterlacer bypass for 1080p** corrects the color of progressive 1080p
  H.264, 8-bit HEVC, AV1 and MPEG-2 on **PS7718.5826N**. The deinterlacer moves it
  half a line up. 10-bit HEVC, VP9, VC-1 and interlaced video keep the
  deinterlacer. The player has to support it.
- **Allow color noise filter bypass for 4K** keeps the fine color detail of 4K
  video on **PS7718.5826N**, Dolby Vision included. For 4K, Fire OS smooths small
  differences in color to hide banding, and film grain with them. The filter is
  off only while a player that asks for it shows its video. Other apps keep it.

The first two controls apply to unencrypted, progressive 4K 4:2:0 video.
Wholphin FEL v1.1.2-fel.9 supports AVC, HEVC and AV1 for these corrections.
The 1080p bypass and both 4K chroma controls leave interlaced video alone. Thanks to [en6ads](https://github.com/signde/firetv-passthrough/issues/11)
for the investigation and test patterns.
