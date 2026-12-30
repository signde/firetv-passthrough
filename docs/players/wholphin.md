# Wholphin FEL

Install [Wholphin FEL](https://github.com/signde/Wholphin/releases) and select **ExoPlayer**. Leave **Always downmix to stereo** off for surround audio and check the Jellyfin dashboard while playing a Profile 7 file. Look for **Direct Play**. If Jellyfin transcodes, check the reason before changing module settings.

## Optional video features

- [4K chroma corrections](../video/chroma.md) require v1.1.2-fel.7 or later.
- For a 3D display, enable [MVC frame packing](../video/mvc.md) in both apps.

## Fire TV AV v0.3.0 on PS7718.5826N

[Full HDR10 bit depth](../video/hdr10.md) and [Correct Dolby Vision brightness](../video/brightness.md) work at the Cube’s video output. Both default to off. You can use them with an existing Wholphin FEL release.

Two features use the ExoPlayer changes in **Wholphin FEL v1.1.2-fel.8 or later**.

- Turn on **[Enable VC-1 decoder](../video/vc1.md)** in Fire TV AV and reboot. Wholphin detects the decoder, reports support to Jellyfin and corrects the timing of VC-1 pictures in MKV files when needed.
- **[Restore DV levels](../video/levels.md)** works independently of the player. The updated player tells the module when to clear level 5 for menus and subtitles on display-led Dolby Vision. Leave the FEL helper enabled for this.

## PGS subtitles

Wholphin handles Blu-ray subtitle colors and sharpness itself. Starting with **v1.1.2-fel.8**, ExoPlayer corrects colors automatically. For 4K output on Cube 3, look for **Sharper image subtitles** in Wholphin’s experimental settings. Neither change requires a Fire TV AV switch.

[Check video playback](../help/video.md) · [Report an issue](../help/report.md)
