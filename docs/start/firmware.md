# Supported firmware

Check **Settings → My Fire TV → About** for the full build number. A matching Fire OS version alone is insufficient. The Cube table omits the trailing `N` in build names such as `PS7718.5826N`.

[Compare features](features.md) · [Cube 3](#cube-3-gazelle) · [Stick 4K Max 2](#stick-4k-max-2-karat)

**Playback-tested** means playback was verified on hardware. **Static review** means
the audio libraries were checked without a playback test on that build. The installer
checks the device and its audio libraries. On Karat it also checks the audio utility.

## Cube 3 (Gazelle)

FEL requires a matching Fire OS build, kernel, and Dolby driver. The TrueHD and
microphone/DSP corrections check the audio libraries separately. Both corrections
have been playback-tested on the builds marked **Yes** in the FEL column. Static
review in the audio column covers basic passthrough only. The DD/DD+ IEC
position fix uses the same stream interface across all three supported Cube 3
audio HAL profiles. We tested DD and DD+ playback, seeking, and pause/resume on
PS7702.4965N and PS7718.5826N, with DTS core as a control.

| Fire OS | Build(s) | Audio passthrough | Dolby Vision FEL |
| --- | --- | --- | --- |
| 7.6.8.8 | PS7688.4591 | Static review | No |
| 7.6.9.0 | PS7690.4714, PS7690.4716 | Static review | No |
| 7.6.9.6 | PS7696.5226, PS7696.5229 | Static review | No |
| 7.6.9.9 | PS7699.4894, PS7699.4896 | Static review | No |
| 7.7.0.2 | PS7702.4965 | Playback-tested | Yes |
| 7.7.0.4 | PS7704.5024 | Static review | No |
| 7.7.0.6 | PS7706.5106 | Static review | No |
| 7.7.0.7 | PS7707.5376 | Static review | No |
| 7.7.1.0 | PS7710.6003 | Static review | No |
| 7.7.1.1 | PS7711.5272 | Playback-tested | Yes |
| 7.7.1.2 | PS7712.5371 | Playback-tested | Yes |
| 7.7.1.3 | PS7713.5443 | Playback-tested | Yes |
| 7.7.1.4 | PS7714.5503, PS7714.5506, PS7714.5507 | Playback-tested | Yes |
| 7.7.1.5 | PS7715.5585 | Playback-tested | Yes |
| 7.7.1.6 | PS7716.5665 | Playback-tested | Yes |
| 7.7.1.7 | PS7717.5741, PS7717.5746 | Playback-tested | Yes |
| 7.7.1.8 | PS7718.5826 | Playback-tested | Yes |

## Stick 4K Max 2 (Karat)

Karat supports audio passthrough only. The module handles it automatically and skips the Fire TV AV app on this device.

| Fire OS | Build(s) | Audio passthrough |
| --- | --- | --- |
| 8.1.4.5 | RS8145.3070N | Static review |
| 8.1.4.9 | RS8149.3133N | Static review |
| 8.1.5.3 | RS8153.3202N | Static review |
| 8.1.5.5 | RS8155.3474N | Static review |
| 8.1.5.8 | RS8158.4105N | Static review |
| 8.1.6.0 | RS8160.3372N, RS8160.3380N | Static review |
| 8.1.6.6 | RS8166.3482N | Static review |
| 8.1.6.9 | RS8169.3556N | Static review |
| 8.1.7.4 | RS8174.3641N, RS8174.3648N | Static review |
| 8.1.8.0 | RS8180.3729N, RS8180.3739N | Static review |
| 8.1.8.2 | RS8182.3811N | Playback-tested |
| 8.1.8.5 | RS8185.3879N, RS8185.3891N, RS8185.3898N | Static review |
| 8.1.8.6 | RS8186.3977N | [Playback-tested](../players/compatibility.md) |
| 8.1.8.7 | RS8187.4052N | Static review |
| 8.1.8.7 | RS8187.4055N | [Playback-tested](../players/compatibility.md#plex-on-karat) |
