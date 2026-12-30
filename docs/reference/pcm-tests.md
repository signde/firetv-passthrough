# PCM playback tests

[Native-rate PCM setup](../audio/native-rate-pcm.md)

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

## Mixer recovery tests

On PS7702.4965N and PS7718.5826N, a stereo mixer track kept playing through 20
starts and stops of a float stereo stream with native-rate PCM on. It also
kept playing through 20 starts and stops of a 5.1 stream with the option off.

On PS7718.5826N, a stereo track that ran dry up to nine times on one
high-resolution output played to its end in all 14 runs, with short writes of 1 to
1535 frames. The one run that was captured matched the source after the fade-in.
