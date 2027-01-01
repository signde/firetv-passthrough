# Fire TV AV

Fire TV AV is an experimental Magisk module for rooted **Fire TV Cube (3rd gen, Gazelle)**
and **Fire TV Stick 4K Max (2nd gen, Karat)** devices. It lets a compatible receiver decode
Dolby Digital, Dolby Digital Plus (including Atmos), and DTS-HD MA/DTS:X from apps that
send those formats. On supported Cube 3 builds, it also enables hardware Dolby Vision
Profile 7 Full Enhancement Layer (FEL) playback in compatible players.

[Downloads](https://github.com/signde/firetv-passthrough/releases) · [Supported firmware](https://signde.github.io/firetv-passthrough/start/firmware/) · [Installation](#installation) · [Updates](#updates-on-cube-3) · [FAQ](https://signde.github.io/firetv-passthrough/start/faq/) · [Changelog](CHANGELOG.md) · [Discuss on XDA](https://xdaforums.com/t/mod-magisk-root-fireos-7-8-fire-tv-av-audio-passthrough-dolby-vision-fel.4804107/)

**Use at your own risk. If it breaks, you keep both pieces.**

<a name="cube-3--gazelle"></a>
<a name="stick-4k-max-2--karat"></a>

## Supported firmware

Check your **exact Fire OS build** before installing. Support varies even within a single Fire OS version.

| Device | What you get | Supported builds |
| --- | --- | --- |
| Fire TV Cube (3rd gen) | Audio passthrough, Fire TV AV app and video features on compatible builds | [Gazelle](https://signde.github.io/firetv-passthrough/start/firmware/#cube-3-gazelle) |
| Fire TV Stick 4K Max (2nd gen) | Audio passthrough only. No Fire TV AV app required. For [Plex](https://signde.github.io/firetv-passthrough/players/compatibility/#plex-on-karat), use the Amazon Appstore version. | [Karat](https://signde.github.io/firetv-passthrough/start/firmware/#stick-4k-max-2-karat) |

## Which ZIP do I need?

**For movies and TV, the main ZIP is usually all you need.** Download it from [Releases](https://github.com/signde/firetv-passthrough/releases).

| File | Who needs it |
| --- | --- |
| `firetv-av-v*.zip` | Everyone. Includes audio passthrough and, on supported Cube builds, Dolby Vision FEL. |
| `firetv-av-native-pcm-v*.zip` | Optional Cube 3 [Zygisk companion](https://signde.github.io/firetv-passthrough/audio/companion/) for additional PCM and USB DAC support. Use the same release as the main module. |

## Installation

1. Back up your setup. Both devices require root and Magisk.
2. Set Fire OS audio to **Best Available** and enable passthrough in your player.
3. [Install the main ZIP in Magisk](https://xdaforums.com/t/unlock-magisk-twrp-firetv-3nd-gen-cube-gazelle-ps7718.4800530/#post-90725061). Reboot and wait about a minute.
4. On Cube 3, open **Fire TV AV** from your launcher or Magisk’s **Action** button. Start with the defaults.

[Full installation guide](https://signde.github.io/firetv-passthrough/start/install/) · [Verify installation](https://signde.github.io/firetv-passthrough/help/)

## Updates on Cube 3

If you are on **v0.2.11 or v0.3.0** with the native PCM companion enabled,
[install both ZIPs in Magisk](https://signde.github.io/firetv-passthrough/start/updates/#manual-update-on-either-device)
before rebooting. The in-app updater works again from v0.3.1 onward.

For other Cube 3 setups on v0.2.10 or later, open **Fire TV AV → Updates → Check for updates**.
Select **Install and restart** to confirm. The app checks signed prereleases and updates an installed, enabled companion too.

For older versions and all Stick updates, use Magisk. [Manual updates and removal](https://signde.github.io/firetv-passthrough/start/updates/)

## Features

<a name="audio-passthrough"></a>
<a name="native-rate-pcm"></a>
<a name="direct-usb-dac-output"></a>
<a name="hide-ac-4-decoder"></a>

<a name="mono-movie-tracks"></a>
<a name="zygisk-companion-for-audiotrack-and-opensl-es-apps"></a>
<a name="when-two-apps-want-the-high-resolution-output"></a>
<a name="apps"></a>
<a name="playback-tests"></a>
<a name="mixer-recovery"></a>
<a name="pcm-limitations"></a>
<a name="what-it-changes-in-fire-os"></a>
<a name="usb-playback-tests"></a>

### Audio

- [Dolby Digital, DD+ Atmos, DTS-HD MA and DTS:X passthrough](https://signde.github.io/firetv-passthrough/audio/passthrough/) on both devices.
- Cube 3 audio sync and stability fixes, including TrueHD playback.
- Optional [native-rate PCM](https://signde.github.io/firetv-passthrough/audio/native-rate-pcm/), [direct USB DAC output](https://signde.github.io/firetv-passthrough/audio/usb-dac/) and [AC-4 decoder hiding](https://signde.github.io/firetv-passthrough/audio/ac4/) on Cube 3.

<a name="dolby-vision-fel"></a>
<a name="picture-filters"></a>
<a name="4k-chroma-settings"></a>
<a name="optional-blu-ray-3d-mvc"></a>

<a name="full-hdr10-bit-depth"></a>
<a name="dolby-vision-brightness"></a>
<a name="dolby-vision-levels"></a>
<a name="enable-vc-1-decoder"></a>

### Video on Cube 3

- [Dolby Vision Profile 7 FEL](https://signde.github.io/firetv-passthrough/video/fel/), [4K chroma corrections](https://signde.github.io/firetv-passthrough/video/chroma/) and [picture filters](https://signde.github.io/firetv-passthrough/video/filters/).
- On **PS7718.5826N**, [full HDR10 and HLG bit depth](https://signde.github.io/firetv-passthrough/video/hdr10/), Dolby Vision [brightness](https://signde.github.io/firetv-passthrough/video/brightness/) and [metadata corrections](https://signde.github.io/firetv-passthrough/video/levels/), [VC-1 decoding](https://signde.github.io/firetv-passthrough/video/vc1/) and [Blu-ray 3D](https://signde.github.io/firetv-passthrough/video/mvc/).

<a name="fire-tv-av-app"></a>
<a name="developer-tools-audio-overlay"></a>

The Cube app also lets you [hide the missing remote prompt](https://signde.github.io/firetv-passthrough/utilities/remote/) and [restore audio details in Developer Tools](https://signde.github.io/firetv-passthrough/utilities/overlay/).

[Compare features by device and firmware](https://signde.github.io/firetv-passthrough/start/features/)

<a name="kodi-fel-audio-settings"></a>
<a name="app-results"></a>

## Compatible FEL players

Install a compatible player separately for Dolby Vision FEL.

[Kodi FEL](https://github.com/signde/xbmc/releases) · [VLC FEL](https://github.com/signde/vlc-fel-android/releases) · [Wholphin FEL](https://github.com/signde/Wholphin/releases) · [Felo](https://github.com/signde/silo-android/releases) · [Felzy](https://github.com/timstephens24/felzy/releases)

[Player setup](https://signde.github.io/firetv-passthrough/players/) · [Kodi audio settings](https://signde.github.io/firetv-passthrough/players/kodi/#audio-settings) · [Audio results by app](https://signde.github.io/firetv-passthrough/players/compatibility/)

<a name="fire-tv-cube-3rd-gen-frequently-asked-questions"></a>
<a name="troubleshooting"></a>
<a name="known-limitations"></a>
<a name="how-it-works"></a>

## Documentation

- [Fire TV AV guides](https://signde.github.io/firetv-passthrough/) · [Cube 3 FAQ](https://signde.github.io/firetv-passthrough/start/faq/)
- [Troubleshooting](https://signde.github.io/firetv-passthrough/help/) · [Known limitations](https://signde.github.io/firetv-passthrough/help/limitations/) · [Report an issue](https://signde.github.io/firetv-passthrough/help/report/)
- [Technical reference](https://signde.github.io/firetv-passthrough/reference/overview/) · [Build instructions](https://signde.github.io/firetv-passthrough/BUILDING/) · [Documentation source](docs/)

<a name="license"></a>

## Credits and license

Thanks to **en6ads** for the audio and video improvements and **Javs** for the audio timing and remote prompt work.
The original audio code is MIT licensed. The kernel helpers retain their GPL
licenses. Thanks to **djnice** for the Android FEL player and kernel-helper work
adapted for Gazelle. Frida retains its own licenses. Distributors must include the
Frida source companion archive alongside the installable module ZIP. [License notices](NOTICE.md)
