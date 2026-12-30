# Installation

Back up your setup and check your [exact firmware build](firmware.md) before installing. Both devices require root and Magisk. Keep ADB available for recovery.

**Use at your own risk. If it breaks, you keep both pieces.**

## Which ZIP do I need?

Download the module ZIPs from [Releases](https://github.com/signde/firetv-passthrough/releases).

| File | Who needs it |
| --- | --- |
| `firetv-av-v*.zip` | Everyone. Install this in Magisk on either supported device. On Cube 3 it includes the Fire TV AV app, FEL support on compatible firmware, [native-rate PCM](../audio/native-rate-pcm.md) for float stereo, [direct USB DAC output](../audio/usb-dac.md) and the [Developer Tools audio overlay](../utilities/overlay.md). |
| `firetv-av-native-pcm-v*.zip` | Optional on Cube 3 only. Install alongside the matching main module for 16-bit stereo or mono from supported [AudioTrack and OpenSL ES apps](../audio/companion.md). Requires Zygisk. |

For audio passthrough, Dolby Vision FEL or the [4K chroma settings](../video/chroma.md), the main ZIP is all you need.
You can leave Zygisk, native-rate PCM and the overlay off.

## First install

1. Set Fire OS audio to **Best Available** and enable passthrough in your player.
   In Nova, choose **system passthrough**.
2. Install `firetv-av-v*.zip` [in Magisk](https://xdaforums.com/t/unlock-magisk-twrp-firetv-3nd-gen-cube-gazelle-ps7718.4800530/#post-90725061). You can install it over a previous
   version. Your saved choices carry over. If you already use the PCM companion,
   install the matching companion update too.
3. Reboot and wait about a minute before starting playback.
4. On Cube 3, follow the [native-rate PCM instructions](../audio/native-rate-pcm.md)
   if you want to enable that feature.

For movies and TV, leave the optional settings at their defaults to start. If you want Dolby Vision FEL, [install a compatible player](../players/index.md). Check [audio passthrough](../audio/passthrough.md) if your receiver reports a different format than expected.

## Open the app

On Cube 3, the module installs **Fire TV AV** automatically. Open it from your
launcher or select **Action** in Magisk. Both open the same screen, replacing
the old Left and Right shortcuts. If you use a custom Apps row in Projectivy,
add **Fire TV AV** to that row. Use the D-pad to highlight a setting and press
Select to change it.

The app shows your saved choices and their current status. It needs no root
grant. Updates preserve your choices. The Stick 4K Max 2 uses the audio
features without installing the app.

## Moving from separate modules

If you use the separate Dolby, DTS, or video modules, the installer disables them.
Once playback works, you can remove them. To go back to those modules, disable Fire
TV AV, re-enable the separate modules, and reboot.

[Check that the module started](../help/index.md) · [Update or uninstall](updates.md)
