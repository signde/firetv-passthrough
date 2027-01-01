# Feature compatibility

Look up your [exact build](firmware.md) first. “Earlier Cube” covers builds marked **Yes** for FEL. On older builds marked **No**, only basic audio passthrough has been reviewed.

| Feature | Earlier Cube 3 with FEL | Cube 3 PS7718.5826N | Stick 4K Max 2 |
| --- | --- | --- | --- |
| [DD, DD+, DTS-HD MA and DTS:X](../audio/passthrough.md) | Yes | Yes | Yes |
| [TrueHD timing and stability fixes](../audio/passthrough.md) | Yes | Yes | No |
| [Dolby Vision FEL](../video/fel.md) | Yes | Yes | No |
| [4K chroma corrections](../video/chroma.md) | Yes | Yes | No |
| [Horizontal chroma position](../video/horizontal-chroma.md) | No | Yes | No |
| [DVD colors](../video/dvd-color.md) | No | Yes | No |
| [Picture filters](../video/filters.md) | By driver | By driver | No |
| [Native-rate PCM](../audio/native-rate-pcm.md) | By audio driver | Yes | No |
| [Direct USB DAC](../audio/usb-dac.md) | No | Yes | No |
| [HDMI input at 48 kHz](../audio/hdmi-input.md) | No | Yes | No |
| [Full HDR10 and HLG bit depth](../video/hdr10.md) | No | Yes | No |
| [Full AV1 bit depth](../video/av1.md) | No | Yes | No |
| [Dolby Vision brightness](../video/brightness.md) | No | Yes | No |
| [Restore DV levels](../video/levels.md) | No | Yes | No |
| [VC-1](../video/vc1.md) | No | Yes | No |
| [Blu-ray 3D](../video/mvc.md) | No | Yes | No |
| [Hide AC-4](../audio/ac4.md) | Yes | Yes | No |
| [Missing remote prompt](../utilities/remote.md) | Yes | Yes | No |
| [Developer Tools audio overlay](../utilities/overlay.md) | Monitor 5.01 | Monitor 5.01 | No |

**Yes** means the feature is available with compatible software and hardware. It does not guarantee playback in every app. See [player results](../players/compatibility.md) for tested combinations.

The Cube checks its drivers before applying picture filters or enabling the high-resolution audio output. The Stick runs the audio module without installing the Fire TV AV app.

For new Cube features, PS7718.5826N is the starting point. Later firmware needs a separate review.
