# Fire TV AV

Fire TV AV is an experimental Magisk module for rooted **Fire TV Cube (3rd gen, Gazelle)**
and **Fire TV Stick 4K Max (2nd gen, Karat)** devices. It lets a compatible receiver decode
Dolby Digital, Dolby Digital Plus (including Atmos), and DTS-HD MA/DTS:X from apps that
send those formats. On supported Cube 3 builds, it also enables hardware Dolby Vision
Profile 7 Full Enhancement Layer (FEL) playback in compatible players.

[Downloads](https://github.com/signde/firetv-passthrough/releases) · [Supported firmware](#supported-firmware) · [Installation](#installation) · [Updates](#updates-on-cube-3) · [FAQ](#fire-tv-cube-3rd-gen-frequently-asked-questions) · [Changelog](CHANGELOG.md) · [Discuss on XDA](https://xdaforums.com/t/mod-magisk-root-fireos-7-8-fire-tv-av-audio-passthrough-dolby-vision-fel.4804107/)

**Use at your own risk. If it breaks, you keep both pieces.**

## Which ZIP do I need?

Download the module ZIPs from [Releases](https://github.com/signde/firetv-passthrough/releases).

| File | Who needs it |
| --- | --- |
| `firetv-av-v*.zip` | Everyone. Install this in Magisk on either supported device. On Cube 3 it includes the Fire TV AV app, FEL support on compatible firmware, [native-rate PCM](#native-rate-pcm) for float stereo, [direct USB DAC output](#direct-usb-dac-output) and the [Developer Tools audio overlay](#developer-tools-audio-overlay). |
| `firetv-av-native-pcm-v*.zip` | Optional on Cube 3 only. Install alongside the matching main module for 16-bit stereo or mono from supported [AudioTrack and OpenSL ES apps](#zygisk-companion-for-audiotrack-and-opensl-es-apps). Requires Zygisk. |
| `firetv-hdcp-guard-v*.zip` | Almost nobody. A separate, experimental and community-supported module for Cube 3 on PS7718.5826N, for development with an HDMI capture device. It keeps unprotected video in Kodi FEL and Wholphin FEL visible when HDCP fails. The output is then unencrypted. Read [its README](hdcp-guard/README.md) first. |

For audio passthrough, Dolby Vision FEL or the [4K chroma settings](#4k-chroma-settings), the main ZIP is all you need.
You can leave Zygisk, native-rate PCM and the overlay off.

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

If the video panel updates but the audio panel stays blank or stuck, try this
option on a Cube 3 with Amazon System Status Monitor 5.01. Turn on **Developer Tools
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
sent over the last few seconds. For example, a 640 kbps DD+ track read about
636 to 642 kbps in testing. Allow a few updates after starting or seeking.

When an app decodes to PCM, the panel uses the active player's decoder details
when available. A player that packs its own IEC 61937 stream can hide the codec
and channel layout. The panel shows `N/A` when it cannot determine a bitrate.

## Picture filters

On Cube 3, open **Fire TV AV → Picture filters**. These choices affect
players that use the Cube’s Amlogic video processing. The module leaves each
filter alone until you change it. **Restore picture defaults** resets all six
picture options. Restart playback for the four filters below. Reboot if you
changed either of the two 4K options.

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

### 4K chroma settings

These options require Fire TV AV v0.2.11 or later on a Cube 3 with
[FEL support](#supported-firmware). Leave the FEL helper enabled even for HDR10
and SDR. The chroma helper uses the same access permissions.

Player support starts with [Wholphin FEL v1.1.2-fel.7](https://github.com/signde/Wholphin/releases),
[Felo v0.3.0](https://github.com/signde/silo-android/releases),
[Kodi FEL 22.0 RC2 experimental.3](https://github.com/signde/xbmc/releases)
and [VLC FEL v0.1.2](https://github.com/signde/vlc-fel-android/releases).

Both options default to off. Choose the options you want in **Picture filters**
and reboot the Cube. Any player that implements the [chroma interface](docs/CHROMA-INTERFACE.md)
can use it without root or registration. You can install a compatible player
later without another reboot. FEL support alone does not enable these corrections.

- **Vertical chroma position** follows the location specified in the video
  stream. This includes the enhancement layer during Profile 7 FEL playback.
- **Bypass deinterlacing for 4K** preserves fine color detail in progressive
  SDR and HDR10 video. It also skips the deinterlacer’s noise reduction and
  deblocking. Dolby Vision already bypasses that processing.

These controls apply to unencrypted, progressive 4K 4:2:0 AVC and HEVC streams. They leave 1080p
and interlaced video alone. Thanks to [en6ads](https://github.com/signde/firetv-passthrough/issues/11)
for the investigation and test patterns.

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

## Full HDR10 bit depth

On a Cube 3 running PS7718, select **Full HDR10 bit depth** in **Fire TV AV**. It
takes effect at once and defaults to off.

For a Dolby Vision display, Fire OS picks the 8-bit 4:4:4 HDMI format that Dolby
Vision needs and keeps it for everything. HDR10 and HLG are then rounded to 8 bits
on their way out, with dithering to hide the steps. With this option on, they go
out as 4:2:2 with 12 bits and that last rounding is skipped. Dolby Vision and SDR
keep the format Fire OS chose, and so does everything on a display that does not
accept 4:2:2. Films are 4:2:0, so 4:2:2 loses no color detail.

The option changes only this last step. It cannot bring back what an app or the
film has already lost. All 10 bits of HDR10 then reach the HDMI output, measured on
a Cube 3 with a test video. Because Fire OS already dithers, expect a subtle
difference: slightly cleaner gradients, not a cure for banding that is in the film.

## Dolby Vision brightness

On a Cube 3 running PS7718, select **Correct Dolby Vision brightness** in **Fire TV
AV**. It takes effect at once and defaults to off.

The Cube sends Dolby Vision slightly too dark. Black is right and bright parts are
almost right, but near black the error is larger: about 11% at 0.002 nits, 6% at
0.02 nits and 1% at 1 nit. This option corrects it. HDR10 and SDR don't have the
error and aren't touched.

It applies when the display does the Dolby Vision processing (display-led). Thanks
to v-lix, who found and measured this on another Amlogic chip, and to p3i, whose
CoreELEC kernel carries the first correction. The amounts here were measured on a
Cube 3.

## Dolby Vision levels

On a Cube 3 running PS7718, select **Restore DV levels** in **Fire TV AV**. It takes
effect at once and defaults to off.

A Dolby Vision film carries metadata in numbered levels, such as the colorist's trims
for dimmer displays (level 2, or level 8 in CM4.0 films) and where the black bars are
(level 5). Fire OS writes this metadata again before it goes to the display and leaves
out levels 4, 5, 6 and 11, the level 2 trims of a CM4.0 film and any level 8 trims
beyond three. It leaves out or changes a CM2.9 film's level 2 trims. This option puts
the film's own levels back. It applies when the display does the Dolby Vision
processing (display-led). What the display does with them is up to the display.

These options show under it while it is on:

- **Level 5 (black bars)**, on: sends the film's level 5. Off sends zeros.
- **Clear level 5 for menus** and **Clear level 5 for subtitles**, on: send zeros
  while one is on screen, so the display can show it in the black bars. The player
  [reports them](docs/DV-LEVELS-INTERFACE.md). While an app that doesn't is on screen,
  either option keeps level 5 at zero. Both also clear the bars added for cropped
  video, so these two options show while either kind of level 5 is on.
- **Auto level 5 for cropped video**, on: adds the black bars around cropped video,
  such as 3840x1600, so they stay dark. Turn it off if your display crops or shifts
  the picture.
- **Level 6 (HDR10 values)**, off: also sends the film's HDR10 brightness values.

The rules are those of p3i's CoreELEC kernel and Kodi. Like p3i, it leaves out a
film's level 8 trims that are not as long as the first one, because they make some
displays go black. Metadata it doesn't understand goes out as Fire OS wrote it.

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

## Enable VC-1 decoder

VC-1 is the video format of many older Blu-rays. The Cube 3 has a hardware
decoder for it, but Fire OS hides it from apps. A player then has to skip the
video, use a slow software decoder or ask its server to convert it.

In **Fire TV AV**, select **Enable VC-1 decoder**, then reboot. This setting
defaults to off. Players that check the Cube’s decoder list can then play VC-1
directly, up to 1080p. A player that leaves out VC-1 on its own needs its own
update. For smooth video from MKV files, it also has to give the decoder the
frame rate and each picture’s display time.

Fire OS’s media libraries do not know the format, so listing the decoder is
not enough. At startup, the module makes copies of four libraries, changes a few
bytes in the entry for a still image format that no Cube decoder uses, and puts
the copies over the originals until the next reboot. Nothing on the system
partition changes. This works on PS7718.5826N, the build it was tested on. The
module checks the build and every library first. On any other build it changes
nothing, and the app shows **Unavailable on this Fire OS build**.

If Fire OS does not finish starting with the option on, unplug the Cube and plug
it in again. The module then leaves the decoder hidden, and the app shows
**Could not start**.

## Native-rate PCM

On Cube 3, this option lets compatible players send PCM at the sample rate
they give Fire OS. A player that sends 44.1 kHz float stereo can keep 44.1 kHz
over HDMI. If the player already resampled the track, Fire TV AV cannot recover
the original rate. Dolby and DTS bitstream passthrough work with this option off.
A [USB DAC](#direct-usb-dac-output) can get its audio the same way.

Native-rate PCM is **off by default**. In **Fire TV AV**, turn on **Native-rate PCM**
and reboot. Wait about a minute before starting playback. If you
also want the [Zygisk companion](#zygisk-companion-for-audiotrack-and-opensl-es-apps), install
it and enable Zygisk before that reboot.

To change the setting from a computer, run one of these commands followed by
`adb reboot`.

```sh
# Turn on native-rate PCM
adb shell "su -c 'sed -i s/^ENABLE_NATIVE_RATE_PCM=0/ENABLE_NATIVE_RATE_PCM=1/ /data/adb/modules/firetv_passthrough/config.sh'"

# Turn off native-rate PCM (default)
adb shell "su -c 'sed -i s/^ENABLE_NATIVE_RATE_PCM=1/ENABLE_NATIVE_RATE_PCM=0/ /data/adb/modules/firetv_passthrough/config.sh'"
```

Fire TV AV sets `highresaudio.enable` only after the [mixer fix](#mixer-recovery)
is active. Float stereo, 32-bit PCM and PCM above 48 kHz can then use the
high-resolution output. Fire OS can still mix in system sounds. Supported 5.1
and 7.1 PCM tracks already use this output with the setting off.

### Zygisk companion for AudioTrack and OpenSL ES apps

Android’s mixer normally plays 16-bit stereo at 48 kHz and copies mono to left
and right. To keep the source rate for those tracks in apps that use Java
`AudioTrack` or OpenSL ES, install `firetv-av-native-pcm-v*.zip` from the same release as
the main module. Turn on **Zygisk** in Magisk and **Native-rate PCM**
in Fire TV AV, then reboot. Zygisk is a system-wide Magisk setting. If you
leave it off, Magisk skips the companion and Fire TV AV still runs.

The Fire TV AV app shows whether the companion needs installation, Zygisk or
a reboot. **Companion enabled** describes the startup configuration. It cannot
tell you whether a specific player uses a supported output path.

The companion uses Zygisk API 4 (Magisk 26.0 or later). It loads into apps
only if native-rate PCM was on at boot and converts tracks only while the
high-resolution output is enabled. If Fire OS refuses a float track, the
player falls back to the format and layout it requested.

- The companion converts 16-bit stereo at 44.1 and 48 kHz to float stereo.
- It converts 16-bit or float mono at 44.1 to 192 kHz to float stereo with
  identical samples on the left and right. The receiver can then upmix the signal.

OpenSL ES players that play from a buffer queue get the same conversion.
Their mono always goes left and right, because OpenSL ES has no way to mark a
track as movie audio. AAudio streams are left alone: AAudio tells the app which
format its stream really has, so a 16-bit stream can't be converted without the
app noticing. AAudio's default format is float, which can use the
high-resolution output without the companion.

### When two apps want the high-resolution output

Fire OS has one high-resolution output, and a track keeps it while it is paused.
With one player paused, the next app's stereo therefore goes through the mixer and
comes out at the paused track's rate: 48 kHz stereo at 44.1 kHz after a paused
44.1 kHz song, for example.

Most players let go when you leave them, but some don't:

| App | After you pause and press Home |
| --- | --- |
| Wholphin | Music keeps it: still held after two and a half minutes, until another app took it. Films and episodes let go within seconds |
| Spotify | Keeps it: still held after an hour. It also takes it as soon as it opens, before you play anything |
| VLC, VRT MAX | Keep it: their track was still open after more than an hour |
| Amazon Music, BBC iPlayer, ITVX, NOS, YouTube | Let go within about 20 seconds |

This was checked on a Cube 3 in December 2026, and app updates can change it. To free
the output yourself, force-stop the paused player. A change of picture mode or an HDMI
reconnect, such as turning on the receiver, frees it too.

Turn on **Release when needed** in Fire TV AV if you often switch from Wholphin Music,
Spotify, VLC or VRT MAX to another player. The switch appears when **Native-rate PCM**
is on. It requires the matching Zygisk companion. Reboot after changing it.

A paused player keeps the output until another app needs it. If it gives up the output,
it can skip up to about a quarter of a second when you resume playback. That’s why
this setting defaults to off.

A player that has queued audio for its next start keeps the output until it starts
or clears its buffer. An empty track can give up the output even if it has never played.

You can also run one of these commands and reboot.

```sh
# A paused app gives up the high-resolution output when another app wants it
adb shell "su -c 'sed -i s/^HIRES_HANDOFF=0/HIRES_HANDOFF=1/ /data/adb/modules/firetv_native_pcm/config.sh'"

# A paused app keeps the output (default)
adb shell "su -c 'sed -i s/^HIRES_HANDOFF=1/HIRES_HANDOFF=0/ /data/adb/modules/firetv_native_pcm/config.sh'"
```

With it on, a paused stereo track gives the output up when another app opens or
resumes a track that needs it, whether either app uses Java `AudioTrack` or OpenSL ES.
This includes float tracks that the companion doesn't convert. When the paused app
plays again, it takes the output back if no other app is playing on it. Otherwise it
plays through the mixer and tries again the next time it resumes.

- A track that was opened but never played gives the output up too, once it has been
  open for 5 seconds.
- A track holding audio that the app has written but not played yet keeps the output,
  because that audio would be lost. That can be a new track, or one the app refilled
  after a stop or a seek while paused. It can give the output up once it has played, or
  once the app flushes it.
- A playing track keeps the output. So does a stopped one for 5 seconds, while it
  plays what it has buffered.
- 5.1 and 7.1 PCM tracks, AAudio streams, Fire OS's own media player and tracks for
  an output device the app chose itself don't give the output up. AAudio streams do
  ask for it.

### Direct USB DAC output

> **Community-supported.** This option is tested and maintained by community members who
> use a USB DAC, not by the module's maintainer. If something doesn't work, open an issue
> with the DAC's name and the module log.

Fire OS plays everything to a USB DAC through Android’s mixer, at one rate for all
apps: 96 kHz with the DAC tested here. With **Direct USB DAC output** on, stereo music
and films go to the DAC at the rate the app plays them, from 44.1 to 192 kHz, without
the mixer. It works for any app that uses `AudioTrack` or OpenSL ES, and needs Cube 3
firmware **PS7718.5826N**. On other builds the switch is unavailable.

1. Install the [Zygisk companion](#zygisk-companion-for-audiotrack-and-opensl-es-apps)
   too. Apps send 16-bit or float audio, and the direct output takes neither: the companion
   opens those tracks as 32-bit. Without it, only the few tracks an app itself sends as 24-
   or 32-bit go direct, and Fire TV AV says so.
2. In Fire TV AV, turn on **Native-rate PCM**, then **Direct USB DAC output** below it.
3. Reboot and wait about a minute before starting playback.

A DAC without 32-bit gets those tracks in the best format it has: 24-bit or 16-bit. With
16-bit music that only leaves out added zeros, so the samples stay the same.

If the DAC doesn't take a track's rate, the track plays through the mixer, as before. So
does multichannel PCM, mixed down to the DAC's channels. HDMI is not affected.

**USB DAC volume control** is on by default:

- The remote's volume buttons change the level of the DAC, for every app. The volume
  starts low, at 4 of 30, when you turn this on. After that the Cube remembers it, also
  when you unplug the DAC. At 30 of 30 the samples reach the DAC unchanged.
- While the DAC is in use, the buttons leave the volume of your display or receiver
  alone. When you unplug it they control that again. The remote learns of the change at
  its first press after that, or after a reboot, and needs a few seconds. Until then the
  buttons still change the display's volume too.
- Some USB-C headphone adapters report an empty jack. Fire OS sends sound to those only
  while something is plugged into the jack, and the volume buttons follow that.
- Fire OS turns headphones on USB down to 4 of 30 after every start, and with an Amazon
  account from Europe it doesn't let them go higher. Both are switched off, so take care
  with headphones.

Turn **USB DAC volume control** off for a **line output**: everything plays at full level,
for an amplifier with its own volume control. Turn the amplifier down first, and
**don't use headphones**. The remote then controls your display or receiver as usual.
The first time, the level goes up only once direct output works, about a minute after the
reboot. After that it stays at full level, also while the Cube starts.

Neither setting touches the volume or mute inside the DAC. Both changes take a reboot,
and updates keep them. When you turn direct USB output off, or disable or remove the module
in Magisk, Android's volume for a USB DAC goes back to what it was before. A DAC in use is
only turned down then: if it was louder before, it is again after the reboot. Fire TV AV
records that volume before it changes anything. If it can't, or if Android doesn't save the
low volume, the setting and both volumes stay as they were.

From a computer, run one of these and reboot. They take care of the volume too, which a
change in `config.sh` by hand doesn't do before the reboot:

```sh
# Turn on direct USB DAC output (native-rate PCM must be on too), or off (default)
adb shell "su -c 'sh /data/adb/modules/firetv_passthrough/scripts/usb-direct.sh on'"
adb shell "su -c 'sh /data/adb/modules/firetv_passthrough/scripts/usb-direct.sh off'"

# Line output: always at full level, not for headphones
adb shell "su -c 'sh /data/adb/modules/firetv_passthrough/scripts/usb-direct.sh line'"

# Volume control with the remote (default). Starts low
adb shell "su -c 'sh /data/adb/modules/firetv_passthrough/scripts/usb-direct.sh volume'"
```

Good to know:

- The DAC gets what the app sends: at 30 of 30, or as line output, every sample is the
  same. That goes for compressed music too, once the app has decoded it. What the app does
  before that isn't changed: Amazon Music resamples songs to 96 or 192 kHz itself.
- While a track plays direct, it has the DAC to itself: other sounds, such as menu
  clicks, are silent. They are back when it pauses or ends.
- An app that starts playing in the first minute or so after a reboot uses the mixer, and
  stays there until it opens a new audio output. Amazon Music keeps the same one for all
  songs, so close the app and open it again.
- A DAC can connect in USB 1.1 mode when you plug it in, where it may offer 16-bit at
  44.1 and 48 kHz only. Music at those rates still goes direct, as 16-bit. Higher rates go
  through the mixer: plug the DAC in again, firmly.
- Don't plug in an E-MU 0404 USB in the first minute or so after a reboot. Some DACs
  can't take many questions right after they are plugged in, and the wait for that (see
  below) isn't active yet. Sound then stops until you unplug the DAC, and direct output
  stays off until the next reboot.
- To keep the remote from changing the display's volume, Fire TV AV tells Fire OS's
  equipment control that a hearing aid is connected. Fire OS then handles the volume
  buttons itself. Nothing else on this build uses that state, but Amazon's usage figures
  may count a hearing aid. With volume control off this isn't done. If you use a real
  Bluetooth hearing aid, its state is left alone: Fire TV AV only takes back its own.

#### What it changes in Fire OS

- Before Android starts, a copy of Fire OS's USB audio list with a direct output is
  mounted over the original. Nothing on the system partition changes.
- Fire OS's USB driver can't hand the DAC over from the mixer to a direct track: the
  audio service hangs and restarts. The audio runtime does the handover, and gives a
  direct track 100 ms of buffer instead of 10 ms, which caused short dropouts.
- The driver also limits every track to 96 kHz, because its list of rates isn't sorted.
  A direct track gets its own rate back if the DAC opens with it.
- When you plug a DAC in, Android asks once for each output what it can do, and the
  driver tries all of its rates each time. An E-MU 0404 USB stopped answering when the
  direct output asked as well, and the audio service restarted over and over. The runtime
  makes the direct output wait half a second first.
- A 32-bit track opens in the DAC's best format if it has no 32-bit. The runtime makes the
  samples fit, with dither where bits are lost.
- The driver has no volume for a direct track. The runtime applies Android's, with
  dither for 16- and 24-bit audio and 20 ms fades.
- All of this checks the build and its exact files first, and stays off if they differ.

#### USB playback tests

On PS7718.5826N, with a MOONDROP Dawn Pro unless another DAC is named. What the USB driver
sent to the DAC was recorded and compared with the source. The files for it are in
[tests/usb-direct-playback](tests/usb-direct-playback/README.md).

- 32-bit at 44.1, 88.2, 96, 176.4 and 192 kHz and 24-bit at 48 kHz: direct, at their own
  rate, every sample the same at 30 of 30. As line output, checked with 32-bit at
  44.1 kHz and 24-bit at 48 kHz, the same.
- A 16-bit 44.1 kHz FLAC in Wholphin, with the companion: direct as 32-bit. As line
  output it matched the file bit for bit. With volume control, every sample was the
  file's times the volume, to the rounding of the last bit.
- Volume steps from 4 to 29 of 30: -38 to -3 dB, exact, also at 192 kHz.
- Tracks straight after a sound, during one, and paused with a sound meanwhile: all
  whole, and the audio service kept running.
- 90 seconds with a busy processor, 12 minutes of playback and a film in Wholphin with
  stereo DTS: no dropouts, and the film was in sync.
- A DAC made to refuse 192 kHz: the track played to its end through the mixer.
- The DAC in USB 1.1 mode, with 16-bit only: 16-bit audio at 44.1 and 48 kHz direct, every
  sample the same at 30 of 30, and an album in Wholphin direct at 44.1 kHz. 192 kHz played
  through the mixer.
- The DAC made to look as if it had 16- and 24-bit only: tracks up to 192 kHz direct as
  24-bit, and what fits in 24 bits stayed the same.
- Unplugging the DAC during stereo music on the direct output, and during a 7.1 film
  through the mixer, moved the sound to HDMI without stopping playback. Plugging it in
  brought the sound back at the volume it had, and the music back to the direct output.
- Apps, on December 27, 2026: Spotify 1.134.2 direct at 44.1 kHz, 7 minutes without a
  dropout, and YouTube direct at 48 kHz. Amazon Music direct at 192 kHz with HD on and at
  96 kHz with HD off, also for a 44.1 kHz song. Only the rate and the path were checked
  with these apps. The samples were compared with the tracks above, on the same path.
- **Release when needed**, once: YouTube after a paused Spotify. YouTube's first track, a
  second long, still went through the mixer. Spotify then let go, and the next was direct.
- Amazon Music started 36 seconds after a reboot, before the audio runtime was ready: it
  played through the mixer without a break. Closed and opened again, it was direct.
- Turned off and rebooted: volume, volume buttons and the mixer were as Fire OS has them.
  Turned on again: it started at 4 of 30.
- Google's USB-C headphone adapter, 24-bit up to 48 kHz: 44.1 and 48 kHz direct as 24-bit,
  every sample the same at 30 of 30, and 192 kHz through the mixer. With an empty jack the
  sound and the volume buttons stayed with the TV, and changed over with a cable in it.
- A DAC with a C-Media chip, USB 1.1, 16-bit at 44.1 and 48 kHz: both direct, every sample
  the same at 30 of 30, and an album in Wholphin direct at 44.1 kHz.
- A minute of sleep during a song in Wholphin, with the Google adapter: it stopped
  cleanly, and was direct again after waking up.
- E-MU 0404 USB, 24-bit up to 192 kHz: plugged in without a crash since the direct output
  waits, once. Nothing was played on it.

### Mono movie tracks

To send dialogue to the center speaker, open **Fire TV AV → Mono movie tracks**
and choose **Center**. Restart the player app. When the player marks a mono
track as movie audio, the companion sends 5.1 PCM over HDMI with only the
center channel carrying sound. Music and other mono tracks stay in stereo.
The companion also keeps stereo for Bluetooth, USB and wired headphones.

Choose **Left and right** to restore the default. You can also run one of
these commands and restart the player app.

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
| Spotify | 16-bit stereo, 44.1 kHz, through OpenSL ES | The companion. Spotify keeps the track it opened when it started: if it started before the hi-res path was on (about a minute and a half after boot), force-stop it and open it again |
| VLC 3.6.5 | 16-bit stereo at the file's rate, through OpenSL ES | The companion. VLC resamples some audio itself to keep its clock, so its output is not bit-exact |
| Netflix, Prime Video, Apple TV, Disney+, Amazon Music Atmos songs | Dolby bitstream (AC-3, E-AC-3, E-AC-3 JOC) | Not affected: passthrough as before |

### Playback tests

On PS7702.4965N, float stereo reached the audio driver at 44.1 and 96 kHz with
Zygisk off. With the companion active, HDMI reported 44.1 and 48 kHz for the
corresponding 16-bit stereo tracks. Switching mono movies to **Center** changed
HDMI output from stereo to 5.1 at the same rate.

The following tests used PS7718.5826N and a Denon AVR-X3900H.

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
- OpenSL ES, from a test app with the companion: 16-bit stereo at 44.1 kHz (with
  each performance mode: latency, latency with effects, power saving and none) and
  at 48 kHz, and 16-bit mono at 44.1 kHz (the same samples left and right), matched
  after the fade-in. Float stereo at 44.1 kHz took the hi-res path without
  conversion and matched. AAudio float stereo at 44.1 kHz (AAudio's default format)
  matched with or without the companion; AAudio 16-bit stereo went through the mixer
  at 48 kHz, as stated below.
- Two apps in turn, with `HIRES_HANDOFF=1`: a track at 44.1 kHz paused, another app
  played 16-bit stereo at 48 kHz, then the first played again. The second app took the
  output as it opened its track, and matched after the fade-in. The first matched before
  the pause and again after it, back on the output. Between the two it lost 0.07 to 0.26 seconds, most with
  blocking writes, and faded in again. This was tested with Java `AudioTrack` (16-bit
  with blocking and non-blocking writes, float) and OpenSL ES as the paused app. An app
  that resumed while the other was still playing went through the mixer. Spotify,
  paused, gave the output up to the test app the same way, and took it back at
  44.1 kHz when it played again (tested with an earlier build).
- Also with `HIRES_HANDOFF=1`: a 48 kHz track that resumed while the other app played at
  44.1 kHz went through the mixer, and took the output back the next time it resumed. A
  paused 48 kHz track that was on the mixer already was left alone. A track that was
  flushed and written to while the other app played kept everything it had taken.
- Opened but never played, also with `HIRES_HANDOFF=1`: a 44.1 kHz OpenSL ES or Java track
  gave the output up to another app's 48 kHz track, then played its whole file on it. Both
  apps matched after the fade-in and nothing was lost. A track that had been written to, and
  one opened 0.3 seconds earlier, kept the output. This was on a TV that takes 16-bit stereo.
- Audio written after a flush and not played yet, also with `HIRES_HANDOFF=1`: a 44.1 kHz
  Java track that waited 7 seconds kept the output when another app opened a 48 kHz track,
  and then played every frame it had taken. The other app went through the mixer. An earlier
  build lost those frames.
- With `HIRES_HANDOFF=0`, the paused track kept the output and lost nothing, and the other
  app went through the mixer.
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

### Mixer recovery

When a high-resolution or multichannel stream closed while the Android mixer
was still playing, Fire OS could free a buffer the mixer still needed. System
sounds and other mixer audio could then stop until the audio service restarted.
Fire TV AV keeps the buffer until the mixer can release it on its next write.
This fix applies even with native-rate PCM off.

The same renderer could also wait forever once a track had run dry a few times, for
example when an app was late with its audio: each time, the last write is shorter than
a full buffer, and the renderer lost count. The high-resolution output then stayed
taken until the audio service restarted. Fire TV AV makes the renderer count such
writes in full.

On PS7702.4965N and PS7718.5826N, a stereo mixer track kept playing through 20
starts and stops of a float stereo stream with native-rate PCM on. It also
kept playing through 20 starts and stops of a 5.1 stream with the option off.

On PS7718.5826N, a stereo track that ran dry up to nine times on one
high-resolution output played to its end in all 14 runs, with short writes of 1 to
1535 frames. The one run that was captured matched the source after the fade-in.

Fire TV AV restores the previous value of `highresaudio.enable` when the audio
runtime stops and retries a failed restore before reconnecting. If Fire OS
restarts the audio service, an existing track can stay at 48 kHz after the
module reconnects. Stop and reopen playback to restore the source rate.

### PCM limitations

- On PS7702.4965N, the 3.0, 4.0, 4.1, 5.0, 6.0 and 6.1 PCM layouts tested at
  48 kHz came out as stereo. The 5.1 and 7.1 controls kept their channel counts.
  This test covered decoded PCM only.
- Fire OS fades in the first 1536 frames (35 ms at 44.1 kHz, 8 ms at 192 kHz)
  each time the output opens.
- AAudio streams are not converted: 16-bit stereo and mono from AAudio still go
  through the mixer.
- Android doesn't run an app's own audio effects (an equalizer, for instance) or
  playback rate changes on a direct output such as the high-resolution one: a
  converted track plays without them (from Android 9's source; not tested).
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
| 8.1.8.6 | RS8186.3977N | [Playback-tested](#app-results) |
| 8.1.8.7 | RS8187.4052N, RS8187.4055N | Static review |

## Updates on Cube 3

For a first install or an upgrade from a version older than **v0.2.10**,
[install the latest release through Magisk](#installation).

If your Cube 3 already runs **v0.2.10 or later**, you can update from the app.

1. Open **Fire TV AV → Updates → Check for updates**. The check includes
   signed GitHub prereleases. Select **What’s new** to read the release notes.
2. If an update is available, select **Install and restart** and confirm.
   Leave the Cube powered on. Fire TV AV verifies the downloads and checks
   your firmware before asking Magisk to install the update.
3. After the Cube restarts, open **Fire TV AV → Updates** to confirm the new version.

If the native PCM companion is installed and enabled, the app updates it
along with the main module. Your settings and Zygisk configuration stay the same.

**Check when Fire TV AV opens** is off by default. If enabled, it checks
only when you open the app. You still confirm each installation.

Finish other pending Magisk updates first. If the updater reports a problem
with pending modules, check them in Magisk before restarting. Keep ADB access
available for recovery. The updater cannot repair a Cube that won't boot.
Manual installation still works on both devices. Use Magisk on Stick 4K Max 2.

## Installation

Back up your setup first. Use a rooted device with Magisk and a supported firmware
build.

**Already running v0.2.10 or later on Cube 3?** You can [update in the app](#updates-on-cube-3).
Use Magisk for first installs, upgrades from older versions and all Stick 4K Max 2
updates. You can also use Magisk to update a Cube 3 manually.

**A 5.1 speaker setup is fine.** Fire TV AV's system packer checks whether the
receiver or TV/eARC chain reports support for eight-channel DTS-HD at 192 kHz
over HDMI. Your receiver can decode a 7.1 soundtrack and play it through your
5.1 speakers. The soundtrack itself can be 5.1 at 48 kHz, too.

If the HDMI chain doesn't report that capability, Fire TV AV leaves DTS-HD
packing to Fire OS. This check doesn't apply to players that pack DTS-HD
themselves or to Dolby audio and Dolby Vision FEL.

1. Set Fire OS audio to **Best Available** and enable passthrough in your player.
   In Nova, choose **system passthrough**.
2. Install `firetv-av-v*.zip` [in Magisk](https://xdaforums.com/t/unlock-magisk-twrp-firetv-3nd-gen-cube-gazelle-ps7718.4800530/#post-90725061). You can install it over a previous
   version. Your saved choices carry over. If you already use the PCM companion,
   install the matching companion update too.
3. Reboot and wait about a minute before starting playback.
4. On Cube 3, follow the [native-rate PCM instructions](#native-rate-pcm)
   if you want to enable that feature.

If you use the separate Dolby, DTS, or video modules, the installer disables them.
Once playback works, you can remove them. To go back to those modules, disable Fire
TV AV, re-enable the separate modules, and reboot. To uninstall Fire TV AV, disable
or remove it and any PCM companion in Magisk, then reboot. Before a firmware update,
disable both modules. Check the new build against the firmware table before
enabling them again.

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

The Karat results in the table are from RS8182.3811N, with Nova 6.4.3, Emby 3.5.63
(`com.mb.android`), and Kodi 21.3. The Cube’s Plex and Jellyfin results are from
PS7702. Kodi and Plezy handle DTS packing themselves. Wholphin used the system packer.
Plezy and Wholphin were tested on Gazelle PS7717 and Karat RS8182.

On RS8186.3977N, [wified reported](https://xdaforums.com/posts/90878057/) that
TrueHD, DTS-HD MA and DD+ worked in Kodi 22 and Plezy 2.26. In Plex 10.6,
TrueHD and DD+ Atmos worked, but DTS-HD MA played as DTS core and DD+ 5.1
without Atmos was silent.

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

## Fire TV Cube (3rd gen) Frequently Asked Questions

**Note: As of December 22, 2026, the latest firmware available OTA from Amazon (PS7719)
has been patched and is no longer rootable.**

<details>

<summary>Can I buy a new device if I want to unlock it?</summary>

Yes, and that will be the case for some time. Amazon manufactures this device in batches.
As of December 2026, the newest reported batch is shipping with PS7711, meaning any Cube
you can currently purchase new should be rootable.

During initial setup, a new device will try to apply a one-time forced update to the latest firmware.
You can bypass this, however, by using one of several techniques noted [here](https://xdaforums.com/t/unlock-magisk-twrp-firetv-3nd-gen-cube-gazelle-ps7718.4800530/post-90725056).
The safest approach is to use a method that blocks Amazon's update URLs.

Once the device is unlocked, it will stay that way because the unlock process disables OTA updates.

</details>

<details>

<summary>Will unlocking my device prevent future updates?</summary>

The unlock process disables OTA updates. Using TWRP, you can flash newer firmware as documented
[here](https://xdaforums.com/t/unlock-magisk-twrp-firetv-3nd-gen-cube-gazelle-ps7718.4800530/post-90725059).

</details>

<details>

<summary>What is the best firmware version for Fire TV AV?</summary>

Amazon does not publish change logs for firmware updates, so it's hard to know everything that has changed.
There is no consensus on the best firmware version. Once the device is unlocked, most of the egregious restrictions Amazon has
applied in newer versions can be reversed. I use recent PS7717 and PS7718 versions and have not observed any major issues.

</details>

<details>

<summary>Why use this device when it only has 100 Mbps Ethernet?</summary>

If you prefer a wired connection and high-bitrate remuxes over 100 Mbps are a concern,
a USB Ethernet adapter can be used to achieve ~350 Mbps, which is over double what the current Ultra HD Blu-ray spec allows.
USB adapters from popular brands using either the ASIX AX88179A or the Realtek RTL8153 chipset are known to work in both
Fire OS and CoreELEC.

</details>

## License

The original audio code is MIT licensed. The kernel helpers retain their GPL
licenses. Thanks to **djnice** for the Android FEL player and kernel-helper work
adapted for Gazelle. Frida retains its own licenses. Distributors must include the
Frida source companion archive alongside the installable module ZIP. [License notices](NOTICE.md)
