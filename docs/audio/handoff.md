# Release when needed

**Cube 3** · Off by default · Reboot to apply

Fire OS has one high-resolution output, and a track keeps it while it is paused.
With one player paused, the next app's stereo therefore goes through the mixer and
comes out at the paused track's rate: 48 kHz stereo at 44.1 kHz after a paused
44.1 kHz song, for example.

## Setup

Turn on **Release when needed** in Fire TV AV if you often switch from Wholphin Music,
Spotify, VLC or VRT MAX to another player. The switch appears when **Native-rate PCM**
is on. It requires the matching Zygisk companion. Reboot after changing it.

A paused player keeps the output until another app needs it. If it gives up the output,
it can skip up to about a quarter of a second when you resume playback. That’s why
this setting defaults to off.

A player that has queued audio for its next start keeps the output until it starts
or clears its buffer. An empty track can give up the output even if it has never played.

## Which apps hold the output?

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

## Handoff rules

With this setting on, a paused stereo track gives the output up when another app opens or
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

[ADB commands](../reference/adb.md#release-when-needed)
