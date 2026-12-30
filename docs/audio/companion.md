# Zygisk companion

**Cube 3** · Optional · Reboot to apply

Android’s mixer normally plays 16-bit stereo at 48 kHz and copies mono to left
and right. To keep the source rate for those tracks in apps that use Java
`AudioTrack` or OpenSL ES, install `firetv-av-native-pcm-v*.zip` from the same release as
the main module. Turn on **Zygisk** in Magisk and **Native-rate PCM**
in Fire TV AV, then reboot. Zygisk is a system-wide Magisk setting. If you
leave it off, Magisk skips the companion and Fire TV AV still runs.

The Fire TV AV app shows whether the companion needs installation, Zygisk or
a reboot. **Companion enabled** describes the startup configuration. It cannot
tell you whether a specific player uses a supported output path.

## How conversion works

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

[Mono movie tracks](mono.md) · [Release when needed](handoff.md) · [Direct USB DAC output](usb-dac.md)
