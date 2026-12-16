# Fire TV AV

Fire TV AV is an experimental Magisk module for rooted **Fire TV Cube (3rd gen, Gazelle)**
and **Fire TV Stick 4K Max (2nd gen, Karat)** devices. It lets a compatible receiver decode
Dolby Digital, Dolby Digital Plus (including Atmos), and DTS-HD MA/DTS:X from apps that
send those formats. On supported Cube 3 builds, it also enables hardware Dolby Vision
Profile 7 Full Enhancement Layer (FEL) playback in compatible players.

[Downloads](https://github.com/signde/firetv-passthrough/releases) · [Supported firmware](#supported-firmware) · [Installation](#installation) · [Changelog](CHANGELOG.md) · [Discuss on XDA](https://xdaforums.com/t/mod-magisk-root-fireos-7-8-fire-tv-av-audio-passthrough-dolby-vision-fel.4804107/)

## Audio passthrough

With **Best Available** selected, Fire OS can render DD/DD+ as Dolby MAT. Fire TV AV
keeps HDMI bypass (mode 6) active so the original DD/DD+ bitstream reaches the receiver.
For DTS-HD, the module preserves the full stream through the system audio packer,
including DTS:X metadata. The player must supply the compressed track. If the server
transcodes it to AAC or the player decodes it to PCM, that is what the module receives.

**Cube 3 TrueHD.** On compatible firmware, the module applies four corrections.

- Applies a 130 ms playback-position correction to Android RAW TrueHD passthrough
  to keep audio in sync. The correction scales with sample rate, including 48, 96
  and 192 kHz and the 44.1 kHz family.
- Limits how much data the vendor TrueHD encoder receives at once to prevent repeated
  packing failures and memory growth on low-bitrate passages.
- Combines the sample rates from matching HDMI MAT entries so apps can see all the
  TrueHD rates the receiver advertises.
- Switches the microphone DSP reference when audio output starts and stops to prevent
  repeated microphone read errors and sustained high CPU usage during audio transitions.

**Stick 4K Max 2.** If Fire OS omits DD or DD+ from its audio capabilities, the module
restores the formats advertised by the connected TV or receiver. It checks Android’s
cached HDMI profiles when it attaches to the audio service and preserves the saved
surround preferences.

## Fire TV AV app

On Cube 3, the module installs **Fire TV AV** automatically. Open it from your
launcher or select **Action** in Magisk. Both open the same screen, replacing
the old Left and Right shortcuts. If you use a custom Apps row in Projectivy,
add **Fire TV AV** to that row. Use the D-pad to highlight a setting and press
Select to change it.

The app shows your saved choices and their current status. It needs no root
grant. Updates preserve your choices. The Stick 4K Max 2 uses the audio
features without installing the app.

**Hide missing-remote prompt** is off by default. Turn it on before restarting a
Cube you use without a Fire TV remote. Fire OS skips the automatic pairing
prompt at startup. You can still pair a remote from Fire TV Settings. Turning
the option off restores the previous Fire OS setting. Disabling or removing
the module and rebooting also restores normal startup behavior. Credit to Javs
for identifying the Fire OS property in [Tesseract VP](https://www.avsforum.com/posts/65052569/).

You can also set `HIDE_REMOTE_PROMPT=1` in
`/data/adb/modules/firetv_passthrough/config.sh` over ADB and reboot.
Set it back to `0` and reboot to restore the automatic prompt.

## Developer Tools audio overlay

On a Cube 3 with Amazon System Status Monitor 5.01, turn on **Developer Tools
audio overlay** in Fire TV AV. Then open Amazon's Developer Tools Menu and turn
on [Advanced Options](https://developer.amazon.com/docs/fire-tv/developer-tools#advanced_options).
The Fire TV AV option defaults to off. You can change it without rebooting.
When you turn off Advanced Options, Fire TV AV detaches within a few seconds.
A small watcher checks the switch every three seconds so the audio readout
returns when you turn Advanced Options back on. Turn off the Fire TV AV
option to stop the watcher too.

For direct passthrough, `DD out (5.1)` means Android reports a 5.1 Dolby Digital
output track. The channel layout can differ from the source or the receiver's
speaker configuration. A tilde marks a bitrate estimate from compressed bytes
sent over the last few seconds. Allow a few updates after starting or seeking.

When an app decodes to PCM, the panel uses the active player's decoder details
when available. A player that packs its own IEC 61937 stream can hide the codec
and channel layout. The panel shows `N/A` when it cannot determine a bitrate.

## Picture filters

On Cube 3, open **Fire TV AV → Picture filters**. These choices affect
players that use the Cube’s Amlogic video processing. The module leaves each
filter alone until you change it. **Restore picture defaults** resets only these
four choices. Restart playback after a reset.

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

<details>
<summary>Two temporary playback tests over ADB</summary>

On the Cube, run one pair at a time from a root shell while a video plays.
The driver can reset these controls at the next playback start. The main switch
also changes individual noise filter bits, so restart playback after testing to
restore your selected filters.

```sh
nr=/sys/devices/platform/multi-di/deinterlace/di0/nr_debug
# Turn off the combined noise reduction stage, then turn it back on.
echo disable > "$nr"
echo enable > "$nr"

# Compare half the picture, then stop the demo.
echo "demo enable" > "$nr"
echo "demo disable" > "$nr"
```

</details>

## Hide AC-4 decoder

In **Fire TV AV**, select **Hide AC-4 decoder**, then reboot. The app
shows **Reboot to apply** when the saved choice differs from the codec list.
This setting defaults to off.

To set it directly from your computer, run **one** of these ADB commands,
then run `adb reboot` to apply the change.

```sh
# Hide the AC-4 decoder
adb shell "su -c 'sed -i s/^HIDE_AC4_DECODER=0/HIDE_AC4_DECODER=1/ /data/adb/modules/firetv_passthrough/config.sh'"

# Restore the AC-4 decoder (default)
adb shell "su -c 'sed -i s/^HIDE_AC4_DECODER=1/HIDE_AC4_DECODER=0/ /data/adb/modules/firetv_passthrough/config.sh'"
```

When enabled, Fire TV AV hides the decoder from apps and removes AC-4 from the
reported HDMI formats. Let the module finish starting before opening Peacock.
Peacock can then select DD+ Atmos on programs that offer it.

## Native-rate PCM over HDMI

Cube 3 only. This setting defaults to off. In **Fire TV AV**, select
**Native-rate PCM over HDMI** and reboot. The app shows **Reboot to apply** until
you do. To set it from your computer instead, run **one** of these ADB commands
and run `adb reboot`.

```sh
# Turn on native-rate PCM
adb shell "su -c 'sed -i s/^ENABLE_NATIVE_RATE_PCM=0/ENABLE_NATIVE_RATE_PCM=1/ /data/adb/modules/firetv_passthrough/config.sh'"

# Turn off native-rate PCM (default)
adb shell "su -c 'sed -i s/^ENABLE_NATIVE_RATE_PCM=1/ENABLE_NATIVE_RATE_PCM=0/ /data/adb/modules/firetv_passthrough/config.sh'"
```

When enabled, the module turns on Fire OS's hi-res PCM path (`highresaudio.enable`)
once its runtime is ready, about a minute after boot, and only with the hi-res
renderer fix below in place. Fire OS then sends float, 32-bit and above-48 kHz PCM
from apps to HDMI at the stream's own rate, without Android's mixer, in stereo, 5.1
or 7.1. 16-bit and float multichannel PCM take this path either way. Apps that
already play float stereo need nothing else. Fire OS still mixes system sounds into
the stream, and an app may resample before it writes.

16-bit stereo at 44.1 and 48 kHz doesn't take the path: Android's mixer resamples
44.1 kHz to 48 kHz. Neither does mono at any rate: the hi-res output has no
1-channel layout, so the mixer copies mono to left and right as 16-bit at 48 kHz.

### Zygisk companion for AudioTrack apps

The companion is a separate Magisk module for apps that play through Java's
`AudioTrack`: download the `firetv-av-native-pcm-v*.zip` asset from
[Releases](https://github.com/signde/firetv-passthrough/releases), install it in
Magisk and reboot. It needs **Zygisk**, turned on in the Magisk app's settings, and
native-rate PCM on. Because it is a module of its own, Magisk
skipping it while Zygisk is off leaves Fire TV AV running. Under **Native-rate PCM
over HDMI**, Fire TV AV shows whether you need to install the companion, enable
Zygisk or reboot. **Companion enabled** means Zygisk is enabled and the companion
was configured at startup. A player can still resample audio or use a different
output path.

The companion converts supported media tracks to float PCM for the hi-res output.

- 16-bit stereo at 44.1 and 48 kHz: float stereo.
- Mono, 16-bit or float, at 44.1 to 192 kHz: float stereo with the same samples
  left and right, so the receiver's sound modes apply (Dolby Surround steers them
  to the center speaker).

It loads into apps only if native-rate PCM was on at boot, and converts a track
only while the hi-res path is on. If Fire OS refuses the float track, the track
opens as the app asked.

Mono movie tracks (ones the player marks as movie content) can go to the center
channel of a float 5.1 track instead, the other five channels silent, as a
receiver plays a 1.0 film track. The receiver then has nothing to upmix. This
applies while audio plays to HDMI; music and other mono tracks, and movie tracks
while Bluetooth, USB or wired headphones are in use, stay left and right. In
**Fire TV AV**, set **Mono movie tracks** (under **Native-rate PCM over HDMI**,
shown while that is on) to **Center**, or run the first command below, then restart
the player app. **Left and right** in the app, or the second command, puts them
back (default).

```sh
# Mono movie tracks on the center channel
adb shell "su -c 'sed -i s/^MONO_MOVIE_CENTER=0/MONO_MOVIE_CENTER=1/ /data/adb/modules/firetv_native_pcm/config.sh'"

# Mono movie tracks left and right (default)
adb shell "su -c 'sed -i s/^MONO_MOVIE_CENTER=1/MONO_MOVIE_CENTER=0/ /data/adb/modules/firetv_native_pcm/config.sh'"
```

### Apps

Tested on PS7718.5826N in December 2026. An app update can change how an app plays
audio, and apps not listed here were not tested.

| App | Audio it plays | Native-rate PCM needs |
| --- | --- | --- |
| YouTube, BBC iPlayer, ITVX, NOS | Float stereo, 48 kHz | Fire TV AV only |
| Wholphin FEL | Float at the file's rate (AAC at 48 kHz, FLAC at 44.1 kHz) | Fire TV AV only; the companion for mono films |
| Amazon Music, HD on | Float, 192 kHz, also for 44.1 kHz songs (the app resamples them) | Fire TV AV only |
| Amazon Music, HD off; VRT MAX | 16-bit stereo, 48 kHz | The companion |
| Paramount+ | 16-bit stereo, 48 kHz | The companion (it converted the track; playback not tested since the mixer fix below) |
| Spotify | 16-bit, 44.1 kHz, through OpenSL ES | Not covered: Android's mixer resamples it to 48 kHz |
| Netflix, Prime Video, Apple TV, Disney+, Amazon Music Atmos songs | Dolby bitstream (AC-3, E-AC-3, E-AC-3 JOC) | Not affected: passthrough as before |

Mono from any app needs the companion.

On PS7718.5826N with a Denon AVR-X3900H:

- With Zygisk off, Magisk skipped only the companion; Fire TV AV loaded, Dolby
  Vision FEL with TrueHD Atmos played in Wholphin, and the hi-res path stayed off.
  With Zygisk and native-rate PCM on, the runtime turned the hi-res path on once it
  was ready with the renderer fix, about a minute after boot.
- 16-bit stereo DTS-in-PCM test streams written by an app through Android's
  `AudioTrack` decoded as DTS on the receiver: DTS-CD at 44.1 kHz and IEC 61937
  at 48 kHz. With the hi-res path off, the same 44.1 kHz stream played as 16-bit
  was resampled to 48 kHz and not decoded.
- Captures of the data Fire OS's hi-res renderer writes to ALSA matched the
  source bit for bit after the fade-in (below): 16-bit stereo at 44.1, 88.2, 96,
  176.4 and 192 kHz; float stereo at 96 and 192 kHz; 16-bit and float 5.1 at
  48 kHz and float 5.1 at 96 kHz; 16-bit 7.1 at 44.1, 96 and 192 kHz and float 7.1
  at 192 kHz. HDMI carried L-PCM at the source's rate and channel count. With the
  companion module, 16-bit stereo at 44.1, 48 and 96 kHz and float stereo at 48 kHz
  matched again.
- Mono: 16-bit at 44.1 and 96 kHz and float at 48 kHz (music) reached ALSA as the
  same exact samples left and right. Movie tracks with the setting at 1, 16-bit at
  48 kHz and float at 192 kHz, reached it as an exact center channel of 5.1, the
  other five channels zero; at 0, the 16-bit 48 kHz movie track went left and right,
  exact; with the companion module, the 16-bit 48 kHz music and movie tracks again
  went left and right, exact. A mono film in Wholphin (float, 48 kHz) played from the center speaker
  only at 1, and as PCM stereo at 0. Not tested: movie tracks while Bluetooth, USB
  or wired headphones are in use.
- Fire OS orders 7.1 differently by format: 16-bit 7.1 reaches ALSA with Android's
  back and side surround pairs swapped, float 7.1 unchanged. It does the same with
  the hi-res path off (stock), so native-rate PCM doesn't change it. Which of the two
  matches the speakers was not tested. Stereo and 5.1 keep their order.

Fire OS's hi-res renderer also takes Android's mixer output (system sounds and apps
that play through the mixer) while a stream plays on it. When that stream closed
while the mixer was playing, Fire OS's audio HAL freed the mixer's renderer buffer
while the mixer still waited on it, and all mixer audio stopped until the audio HAL
restarted. The module's runtime skips that release while the mixer is writing, and
the mixer releases the buffer itself on its next write. The runtime does this
whether or not native-rate PCM is on, because multichannel PCM uses the same
renderer. Native-rate PCM waits for it: the runtime turns the hi-res path on only
once this fix is in the audio HAL. Before that, or if the fix can't be installed on
a firmware, new stereo tracks use Android's mixer as on stock. When the runtime
ends, it puts `highresaudio.enable` back as it found it, or removes it if it wasn't
set; if that fails, it tries again before it next attaches to the audio HAL.
On PS7718.5826N, a test app's 16-bit tone through the mixer kept playing while a float
stereo stream on the hi-res path opened and closed 20 times, and with native-rate PCM
off while a 16-bit 5.1 stream did. Without this, it stopped at the first close.

Limitations:

- Fire OS fades in the first 1536 frames (35 ms at 44.1 kHz, 8 ms at 192 kHz)
  each time the output opens.
- Only apps that write through Android's Java `AudioTrack` are converted. 16-bit
  stereo from OpenSL ES or AAudio still goes through the mixer.
- Native-rate PCM changes take a reboot. Apps read the mono setting when they
  start: restart them after changing it.
- While system sounds or other mixer audio play, Fire OS mixes them into the hi-res
  output, resampled to its rate (with a 96 kHz stream, a 48 kHz test tone through
  the mixer came out at its own level, and everything else at -98 dBFS).
- Lip sync was correct in YouTube, BBC iPlayer and Wholphin (a stereo AAC sync
  test), which write float and take this path without the library, and in VRT MAX,
  whose 16-bit audio the library converts. Not tested: samples while an app changes
  its own volume.

## Dolby Vision FEL

On Cube 3, a compatible player supplies both layers of the Profile 7 stream. The Cube
decodes the layers in hardware and combines them in the Dolby Vision composer. Install
[Kodi FEL](https://github.com/signde/xbmc/releases),
[VLC FEL](https://github.com/signde/vlc-fel-android/releases), or
[Wholphin FEL](https://github.com/signde/Wholphin/releases) separately. Other players
can use the same [FEL interface](docs/FEL-INTERFACE.md) if they implement it.

You can install the player before or after the module. Once the module is running,
the player needs neither a root grant nor another reboot. To use audio passthrough
alone, set `ENABLE_FEL=0` in `/data/adb/modules/firetv_passthrough/config.sh` and reboot.

## Optional Blu-ray 3D (MVC)

MVC 3D is **off by default**. Leave it off for audio passthrough and Dolby Vision FEL/MEL.
For frame-packed Blu-ray 3D playback, use a Cube 3 running **PS7718.5826N**, a
3D-capable HDMI chain and a compatible player. In **Fire TV AV**,
select **Blu-ray 3D (MVC)**. The app shows whether the helper is running or unavailable. In Wholphin FEL,
enable **Blu-ray 3D (MVC) frame packing** in the experimental settings and Direct Play
an MVC MKV with ExoPlayer. [MVC player interface](docs/MVC3D-INTERFACE.md)

## Supported firmware

**Playback-tested** means playback was verified on hardware. **Static review** means
the audio libraries were checked without a playback test on that build. The installer
checks the device and its audio libraries. On Karat it also checks the audio utility.

### Cube 3 / Gazelle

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

### Stick 4K Max 2 / Karat

Karat supports audio passthrough only. The module handles it automatically and skips the Fire TV AV app on this device. Build `RS8185.3879N` is unreviewed.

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

## Installation

Back up your setup first. Use a rooted device with Magisk and a supported firmware
build. For DTS-HD, the receiver or TV/eARC chain must advertise eight-channel DTS-HD
at 192 kHz.

1. Set Fire OS audio to **Best Available** and enable passthrough in your player.
   In Nova, choose **system passthrough**.
2. Download the `firetv-av-v*.zip` module asset from [Releases](https://github.com/signde/firetv-passthrough/releases).
   Install it in Magisk and reboot. You can install it over previous versions.
3. Optional, Cube 3 only: for [native-rate PCM](#native-rate-pcm-over-hdmi) from apps
   that play 16-bit stereo or mono, also install the `firetv-av-native-pcm-v*.zip`
   asset from the same page and turn on Zygisk in Magisk's settings.
4. Wait about a minute after boot before starting playback.

If you use the separate Dolby, DTS, or video modules, the installer disables them.
Once playback works, you can remove them. To go back to those modules, disable Fire
TV AV, re-enable the separate modules, and reboot. To uninstall Fire TV AV, disable
or remove it in Magisk and reboot. Disable it before a firmware update and check
the new build against the firmware table before enabling it again.

### Kodi FEL audio settings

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

## App results

DTS output depends on the player and server. These are the results for the tested samples.

| App | Cube 3 / Gazelle | Stick 4K Max 2 / Karat |
| --- | --- | --- |
| Nova, system passthrough | ✅ DTS-HD MA, DTS:X | ✅ DTS-HD MA, DTS:X |
| Emby 3.5.63 | ✅ DTS-HD MA, DTS:X | ✅ DTS-HD MA, DTS:X |
| Kodi 21 | ✅ DTS-HD MA, DTS:X | ✅ DTS-HD MA, DTS:X |
| Plezy 2.22.0 | ✅ DTS-HD MA, DTS:X | ✅ DTS-HD MA, DTS:X |
| Wholphin 1.0.8 | ✅ DTS-HD MA, DTS:X | ✅ DTS-HD MA, DTS:X |
| Plex 2026.19.1 | ❌ AAC transcode | ✅ DTS-HD MA, DTS:X |
| Jellyfin Android TV 0.19.10 | ⚠️ DTS core or ❌ AAC transcode | ⚠️ DTS core |

Karat results are from RS8182.3811N, with Nova 6.4.3, Emby 3.5.63
(`com.mb.android`), and Kodi 21.3. The Cube’s Plex and Jellyfin results are from
PS7702. Kodi and Plezy handle DTS packing themselves. Wholphin used the system packer.
Plezy and Wholphin were tested on Gazelle PS7717 and Karat RS8182.

## Known limitations

- **FEL frame rate and seeking.** Playback, audio, and seeking have been checked at
  24 fps and at 25 fps over SMB on PS7717. 4K60 FEL can drop frames. Kodi may log
  recoverable warnings during seeks. On PS7711.5272N, one Cube rebooted when Kodi
  switched from P7 FEL to HDR10. The kernel logged video canvas warnings. The cause is unknown.
- **Unsupported FEL sample.** `DV FEL All Layers Test (Woman at 80s).mkv` (the rainbow
  pinwheel) uses different picture ordering and GOP structures in its base and enhancement
  layers. This violates [Dolby’s Profile 7 layer-alignment requirement](https://ott.dolby.com/OnDelKits/Dolby_Vision_Online_Delivery_Kit/v1/Documentation/Specs/Visio_Profiles/help_files/topics/c_notes_profile_public.html).
- **Audio transitions.** Invoking Alexa during TrueHD can trigger repeated microphone
  errors. Kodi can also have trouble switching from PCM to compressed output.
- **DTS-HD.** The tested source profile uses 48 kHz audio with 512-sample DTS core
  frames. Other source profiles and receiver hotplug during playback remain untested.
- **Peacock on Karat.** Live streams can intermittently freeze at startup. Reopen
  the stream, or reboot into Fire OS if playback stays frozen.

## Troubleshooting

Run these commands from a root shell after the module has finished starting.

```sh
aparam get 0 hdmi_format
cat /data/adb/modules/firetv_passthrough/status.txt
tail -40 /data/adb/modules/firetv_passthrough/dolby.log
tail -40 /data/adb/modules/firetv_passthrough/dts.log
```

Expect `hdmi_format=6` for HDMI bypass and `ACTIVE` for the DTS component.
On a Cube configured for FEL, the following command should return a status starting with `READY`.

```sh
cat /data/adb/modules/firetv_passthrough/video/fel-status.txt
```

If playback fails, stop and reopen the stream. Repeated audio-service failures
stop further DTS attachment. Check the logs before retrying and run only one set
of audio hooks at a time. When reporting a problem, include the device, exact Fire
OS build, module and player versions, HDMI chain, source format, receiver readout,
and the output above while the problem is happening.

## How it works

The Dolby component restores HDMI bypass after boot, wake, and service restarts.
On both devices, bypass stays active during display refresh-rate changes. The DTS
component packs the HD stream into IEC 61937 bursts in memory. The audio services
respond to startup and playback events without polling HDMI while idle.

On Karat, Magisk overlays a copy of the device’s own audio utility to correct a
crash on exit. The module uses the installed vendor audio libraries and player
APKs. The FEL helpers are built from the included kernel-module sources. Frida
runs on the device without ADB or a computer and captures no audio.

## License

The original audio code is MIT licensed. The kernel helpers retain their GPL
licenses. Thanks to **djnice** for the Android FEL player and kernel-helper work
adapted for Gazelle. Frida retains its own licenses. Distributors must include the
Frida source companion archive alongside the installable module ZIP. [License notices](NOTICE.md)
