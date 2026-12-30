# Native-rate PCM

**Cube 3** · Off by default · Reboot to apply

On Cube 3, this option lets compatible players send PCM at the sample rate
they give Fire OS. A player that sends 44.1 kHz float stereo can keep 44.1 kHz
over HDMI. If the player already resampled the track, Fire TV AV cannot recover
the original rate. Dolby and DTS bitstream passthrough work with this option off.
A [USB DAC](usb-dac.md) can get its audio the same way.

## Setup

Native-rate PCM is **off by default**. In **Fire TV AV**, turn on **Native-rate PCM**
and reboot. Wait about a minute before starting playback. If you
also want the [Zygisk companion](companion.md), install
it and enable Zygisk before that reboot.

Fire TV AV sets `highresaudio.enable` only after the [mixer fix](../help/audio.md#mixer-recovery)
is active. Float stereo, 32-bit PCM and PCM above 48 kHz can then use the
high-resolution output. Fire OS can still mix in system sounds. Supported 5.1
and 7.1 PCM tracks already use this output with the setting off.

## Which settings do I need?

- For float stereo, start with the main module alone.
- For 16-bit stereo and mono, see the [Zygisk companion](companion.md).
- If a paused app holds the output, see [Release when needed](handoff.md).
- For an external USB DAC, read the [volume precautions](usb-dac.md) before enabling direct output.

## Tested apps

Tested on PS7718.5826N in December 2026. An app update can change how an app plays
audio, and apps not listed here were not tested.

| App | Audio it plays | Native-rate PCM needs |
| --- | --- | --- |
| YouTube, BBC iPlayer, ITVX, NOS | Float stereo, 48 kHz | Fire TV AV only |
| Wholphin FEL | Float at the file's rate (AAC at 48 kHz, FLAC at 44.1 kHz) | Fire TV AV only; the companion for mono films |
| Amazon Music, HD on | Float, 192 kHz, also for 44.1 kHz songs (the app resamples them) | Fire TV AV only |
| Amazon Music, HD off; VRT MAX | 16-bit stereo, 48 kHz | The companion |
| Paramount+ | 16-bit stereo, 48 kHz | The companion (it converted the track; playback not tested since the [mixer fix](../help/audio.md#mixer-recovery)) |
| Spotify | 16-bit stereo, 44.1 kHz, through OpenSL ES | The companion. Spotify keeps the track it opened when it started: if it started before the hi-res path was on (about a minute and a half after boot), force-stop it and open it again |
| VLC 3.6.5 | 16-bit stereo at the file's rate, through OpenSL ES | The companion. VLC resamples some audio itself to keep its clock, so its output is not bit-exact |
| Netflix, Prime Video, Apple TV, Disney+, Amazon Music Atmos songs | Dolby bitstream (AC-3, E-AC-3, E-AC-3 JOC) | Not affected: passthrough as before |

## Limitations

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

[Playback measurements](../reference/pcm-tests.md) · [ADB commands](../reference/adb.md#native-rate-pcm)
