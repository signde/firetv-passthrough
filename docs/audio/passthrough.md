# Audio passthrough

Set Fire OS audio to **Best Available** and enable passthrough in your player. In Nova, use **system passthrough**. For Kodi FEL, see the [Kodi settings](../players/kodi.md).

Start with the main module. You can leave native-rate PCM and Zygisk off.

## Dolby Digital and DTS

With **Best Available** selected, Fire OS can render DD/DD+ as Dolby MAT. Fire TV AV
keeps HDMI bypass (mode 6) active so the original DD/DD+ bitstream reaches the receiver.
For DTS-HD, the module preserves the full stream through the system audio packer,
including DTS:X metadata. The player must supply the compressed track. If the server
transcodes it to AAC or the player decodes it to PCM, that is what the module receives.

## DTS-HD and 5.1 speakers

**A 5.1 speaker setup is fine.** Fire TV AV's system packer checks whether the
receiver or TV/eARC chain reports support for eight-channel DTS-HD at 192 kHz
over HDMI. Your receiver can decode a 7.1 soundtrack and play it through your
5.1 speakers. The soundtrack itself can be 5.1 at 48 kHz, too.

If the HDMI chain doesn't report that capability, Fire TV AV leaves DTS-HD
packing to Fire OS. This check doesn't apply to players that pack DTS-HD
themselves or to Dolby audio and Dolby Vision FEL.

## Cube 3 TrueHD

On compatible firmware, the module applies four corrections.

- Applies a 130 ms playback-position correction to Android RAW TrueHD passthrough
  to keep audio in sync. The correction scales with sample rate, including 48, 96
  and 192 kHz and the 44.1 kHz family.
- Limits how much data the vendor TrueHD encoder receives at once to prevent repeated
  packing failures and memory growth on low-bitrate passages.
- Combines the sample rates from matching HDMI MAT entries so apps can see all the
  TrueHD rates the receiver advertises.
- Switches the microphone DSP reference when audio output starts and stops to prevent
  repeated microphone read errors and sustained high CPU usage during audio transitions.

## Stick 4K Max 2

If Fire OS omits DD or DD+ from its audio capabilities, the module
restores the formats advertised by the connected TV or receiver. It checks Android’s
cached HDMI profiles when it attaches to the audio service and preserves the saved
surround preferences.

[App results](../players/compatibility.md) · [Troubleshoot audio](../help/audio.md)
