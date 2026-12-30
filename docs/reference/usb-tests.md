# USB DAC driver and playback tests

[Direct USB DAC setup and volume controls](../audio/usb-dac.md)

## What it changes in Fire OS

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

## USB playback tests

On PS7718.5826N, with a MOONDROP Dawn Pro unless another DAC is named. What the USB driver
sent to the DAC was recorded and compared with the source. The files for it are in
[tests/usb-direct-playback](https://github.com/signde/firetv-passthrough/tree/main/tests/usb-direct-playback).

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
