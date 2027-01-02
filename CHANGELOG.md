# Changelog

## 0.4.0 (experimental)

Thanks to [en6ads](https://github.com/en6ads) for the picture controls and HDMI input fixes.

On Cube 3 **PS7718.5826N**, five new picture options default to off.

- [Horizontal chroma position](docs/video/horizontal-chroma.md) corrects a half-pixel color shift on affected video.
- [Full AV1 bit depth](docs/video/av1.md) preserves 10-bit gradients in 1080p AV1.
- [Correct DVD colors](docs/video/dvd-color.md) converts SD colors for HD and 4K output.
- [Player-controlled bypasses](docs/video/chroma.md) keep color aligned in progressive 1080p and preserve fine color detail in 4K. Wholphin FEL v1.1.2-fel.9 supports both.

For USB DAC users, the audio service now stays active when HDMI input is open at startup. The optional [HDMI input at 48 kHz](docs/audio/hdmi-input.md) setting fixes distorted or missing sound on affected setups.

## 0.3.1 (experimental)

Fixes the Cube 3 updater’s “Companion status changed” error. The app now checks
the native PCM companion separately from the list of settings. Adding or
reordering settings no longer affects which modules the app updates.

**Upgrading from v0.2.11 or v0.3.0 with the companion enabled?** Install both
v0.3.1 ZIPs in Magisk before rebooting. Future updates can use the app again.
If the companion is absent or disabled, use the in-app updater as usual.

Thanks to [Wagmans](https://xdaforums.com/posts/90885315/) for reporting this.

## 0.3.0 (experimental)

### Fire TV Cube (3rd gen)

- Fixes a stale Dolby Vision enhancement frame that could cause vertical stripes in HDHomeRun after leaving FEL playback.
- Fixes a hang that could leave the next app silent with choppy video after a short first write to the high-resolution PCM output.

The following options require **PS7718.5826N** and are off by default.

- [Full HDR10 bit depth](docs/video/hdr10.md) preserves 10-bit gradients for HDR10 and HLG on compatible HDMI connections.
- [Correct Dolby Vision brightness](docs/video/brightness.md) corrects dark shades in display-led Dolby Vision. [Restore Dolby Vision levels](docs/video/levels.md) restores film metadata and lets compatible players tell the Cube when menus or subtitles are visible.
- [Enable VC-1 decoder](docs/video/vc1.md) makes hardware decoding available to compatible players for older Blu-ray titles.
- [Direct USB DAC output](docs/audio/usb-dac.md) lets compatible apps play stereo PCM at the source rate. This feature is experimental and community-supported. Keep volume control on for headphones. Line output runs at full volume.

Thanks to [en6ads](https://github.com/en6ads) for the picture controls, VC-1 support, USB DAC work and PCM fix.

### Installation and documentation

- Both installers verify the packaged defaults and payload manifest before restoring your settings.
- The [documentation](docs/index.md) now includes device and player compatibility, setup guides, troubleshooting and technical references.

### Fire TV Stick 4K Max (2nd gen)

- Adds Karat audio profiles for RS8186.3977N, RS8187.4052N and RS8187.4055N. RS8185.3879N, RS8185.3891N and RS8185.3898N match an existing profile.
- Thanks to [wified](https://xdaforums.com/posts/90878057/) for testing RS8186.3977N. See [app results](docs/players/compatibility.md) for the Plex 10.6 limitations. The other five builds passed static review only.

## 0.2.11 (experimental)

- Adds **Vertical chroma position** and **Bypass deinterlacing for 4K** under **Picture filters** on Cube 3. Both default to off and require a reboot and a compatible player. The first follows the video’s chroma placement. The second avoids a loss of color detail in progressive 4K SDR and HDR10 playback.
- Includes the [Cube 3 FAQ](docs/start/faq.md) and updated installation and upgrade instructions. Thanks to [dav-hofmann](https://github.com/signde/firetv-passthrough/pull/13) for the installation guide link.
- Thanks to [en6ads](https://github.com/signde/firetv-passthrough/issues/11) for the research and test clips.

## 0.2.10 (experimental)

These changes apply to Fire TV Cube 3. The main module still works without Zygisk.

- Adds **Updates** to Fire TV AV. Check signed GitHub prereleases from the Cube, review the changes and confirm installation and restart. The app includes the native PCM companion when it is installed and enabled. Optional checks when the app opens default to off.
- Fixes a hang when Fire OS accepts only part of a write to the high-resolution PCM output.
- The optional native-rate PCM companion now supports compatible OpenSL ES players, including 16-bit stereo and mono.
- **Release when needed** lets a paused player give up the high-resolution output when another app needs it. This helps when switching between players that use different sample rates. A player that gives up the output can skip up to about a quarter of a second when it resumes. Audio queued for a delayed start stays protected.
- To use this option, install both matching ZIPs, enable Zygisk, then turn on **Native-rate PCM over HDMI** and **Release when needed** in Fire TV AV. Reboot to apply. Both switches default to off.

Thanks to [en6ads](https://github.com/en6ads) for the [PCM write fix](https://github.com/signde/firetv-passthrough/pull/9), [OpenSL ES support](https://github.com/signde/firetv-passthrough/pull/10) and [player handoff](https://github.com/signde/firetv-passthrough/pull/12).

## 0.2.9 (experimental)

These changes are for Fire TV Cube 3. Both new options default to off. The main module still works without Zygisk.

- **Native-rate PCM over HDMI** lets compatible players send stereo PCM at the rate they supply. For example, a player that sends 44.1 kHz float audio can keep that rate instead of going through Android’s 48 kHz mixer. Enable it in Fire TV AV and reboot.
- The optional **native-rate PCM companion** adds support for 16-bit stereo and mono from apps that use Java `AudioTrack`. It requires Zygisk and native-rate PCM. Mono movies play through left and right by default. Choose **Center** to use the center channel of a 5.1 signal, then restart the player.
- Fixes a Cube 3 audio hang when a multichannel or high-resolution stream closes while another app or system sound is playing. This fix applies even with native-rate PCM off.
- **Developer Tools audio overlay** restores audio information in Amazon’s Advanced Options on System Status Monitor 5.01. It shows the format, channel layout and estimated bitrate when available. Turn it on in Fire TV AV, then enable Advanced Options in Amazon’s Developer Tools Menu. No reboot needed.

Thanks to [en6ads](https://github.com/en6ads) for the [PCM support and mixer fix](https://github.com/signde/firetv-passthrough/pull/7) and the [app controls](https://github.com/signde/firetv-passthrough/pull/8).

## 0.2.8 (experimental)

- Adds a Picture filters menu for Cube 3. You can adjust deblocking, temporal noise reduction, sharpening and edge smoothing. Fire OS keeps its defaults until you change a filter. Thanks to en6ads for testing these controls.

- Adds a Fire TV AV launcher tile on Cube 3 for MVC, AC-4 and an optional switch to hide the missing-remote prompt at startup. All three default to off. Magisk Action opens the same screen. Thanks to Javs for the remote-prompt switch.

- Corrects the playback position for app-packed Dolby Digital and Dolby Digital Plus on Cube 3. This keeps Kodi’s IEC packer in sync after seeks and pauses with audio delay supervision enabled. DTS core, DTS-HD and TrueHD are unchanged. Thanks to Javs for the original position tracker.

## 0.2.7 (experimental)

- Adds **Hide AC-4 decoder** for Fire TV Cube 3. It defaults to off. To enable it, open the module’s **Action** menu in Magisk, press **Right**, then reboot. Press **Left** in the menu for the separate MVC setting.
- With AC-4 hidden, Peacock selected DD+ Atmos during a live 4K Dolby Vision match. Audio availability depends on the program.

## 0.2.6 (experimental)

- Adds optional Blu-ray 3D MVC frame packing on Fire TV Cube 3 firmware PS7718.5826N, contributed by en6ads. MVC is off by default. The module’s **Action** button in Magisk toggles it and updates preserve the setting. Audio passthrough and Dolby Vision FEL/MEL work with MVC off.
- Supports right-eye-first titles and lets compatible players display menus and subtitles for both eyes. Turning MVC off during startup waits for the loader and unloads the helper.

## 0.2.5 (experimental)

- Adds hardware-tested Dolby Vision Profile 7 FEL support on six Cube 3 builds: PS7713.5443N, PS7714.5503N, PS7714.5506N, PS7714.5507N, PS7715.5585N and PS7716.5665N. Builds 5585 and 5665 share one verified FEL helper.
- Enables the existing RAW TrueHD timing, packing, HDMI capability and microphone/DSP fixes for the audio libraries in build 5443 and all three 7.7.1.4 builds. Builds 5585 and 5665 already matched the audio checks in v0.2.4.

## 0.2.4 (experimental)

- Corrects RAW TrueHD lip sync on Cube 3 by applying the firmware’s 130 ms DD+ timing adjustment to RAW TrueHD at all supported sample rates, including 48 and 96 kHz.
- Feeds the Cube 3 TrueHD encoder smaller batches to prevent audio dropouts and rising memory use during low-bitrate passages.
- Combines TrueHD sample rates from all matching HDMI capability entries and refreshes Android’s cache when needed. This restores 96 kHz passthrough on setups where Fire OS read only the first entry.
- Adds hardware-tested Cube 3 FEL support on PS7711.5272N, PS7712.5371N, PS7717.5746N and PS7718.5826N. All four builds also support audio passthrough and the TrueHD microphone/DSP and RAW playback fixes.
- Includes the Stick 4K Max 2 fixes from 0.2.3-rc.1. Mode 6 survives frame-rate changes, and apps can recover DD/DD+ passthrough when Fire OS omits formats advertised by the connected TV or receiver.

## 0.2.3-rc.1 (experimental prerelease)

- Refresh stale Android HDMI capabilities after audio-hook attachment when needed, without changing saved surround preferences.
- Retains Karat HDMI bypass when Fire OS restores mode 5 during frame-rate changes.
- Restores missing DD/DD+ HDMI capability replies in bypass mode, limited to formats supported by the connected display.
- Uses the existing on-device audio hook, with no periodic HDMI polling.
- Gazelle audio/FEL and the supported firmware profiles are unchanged. HDR output enhancements are not included.
- Tested on Karat RS8182.3811N with Prime frame-rate switching, DD/DD+ passthrough, reboot and audio-service recovery. The intermittent Peacock live-stream startup stall remains unresolved.

## 0.2.2 (experimental)

- Fixes Gazelle FEL flicker while preserving protection against green flashes during seeking.
- Tracks composer-mode writes and applies necessary corrections before the frame configuration is applied.
- Tested in Kodi FEL and VLC FEL on 7.7.0.2 (PS7702.4965N) and 7.7.1.7 (PS7717.5741N), including pause/resume and seeking.
- Audio handling, Karat and firmware compatibility are unchanged. HDR output enhancements are not included.

## 0.2.1 (experimental)

- Fixes a Gazelle regression in the TrueHD microphone correction: temporary audio outputs could trigger DSP errors and sustained high CPU usage during streaming playback.
- Coordinates DSP reference changes with actual playback and teardown; retains mode 6 and TrueHD passthrough.
- Tested on PS7717 with ESPN audio transitions and TrueHD pause/resume, seeking and stopping. Karat and FEL are unchanged. HDR output enhancements are not included.

## 0.2.0 (experimental candidate)

- Renames the module to Fire TV AV; retains the existing Magisk ID for upgrades.

- Combines audio passthrough and Gazelle hardware FEL.
- Retains Gazelle audio bypass through refresh-rate changes.
- Recovers when Fire OS replaces the audio service during startup attachment, with bounded retries.
- Corrects the Gazelle voice DSP reference format on audio-output startup to prevent the TrueHD microphone error storm.
- Exposes a shared, opt-in FEL interface for compatible players without an app whitelist or installation-order requirement.
- Enforces ioctl session ownership, serializes queue/stop operations and rejects invalid inputs.
- Validated Kodi FEL network playback, MEL/P5/P8 fallback and TrueHD on PS7717.
  4K60 frame pacing remains deferred.
- Documents Kodi audio delay supervision and multichannel PCM settings.
- Migrates the standalone video module. Karat remains audio-only.

## 0.1.0 (experimental, 2026-10-09)

- Combines Dolby v0.3.2 and DTS v0.2.0 into one Magisk module for Gazelle and Karat.
- Keeps HDMI bypass recovery, the Karat audio utility fix, and both DTS packers.
- Retains the reviewed firmware profiles and unknown-library rejection.
- Disables the separate modules during installation; reboot completes migration.

Smoke-tested on Gazelle PS7717.5741 and Karat RS8182.3811N, including DTS-HD MA,
DTS:X and boot/wake/audio-service recovery. Gazelle DD+ Atmos also passed; Karat
Dolby playback remains unverified with the combined package. The broader firmware
and app tables retain results from the separate modules.
