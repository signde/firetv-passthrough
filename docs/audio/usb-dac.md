# Direct USB DAC output

**Cube 3 · PS7718.5826N** · Off by default · Reboot to apply

!!! warning "Experimental · Community-supported"
    The contributors who use USB DACs test this feature. Include your DAC model and the module log in [problem reports](../help/report.md).

!!! danger "Check the volume before connecting headphones"
    Keep **USB DAC volume control** on for headphones. **Line output runs at full volume**, including during startup. Use it only with a separate volume control and turn down the amplifier first. Direct USB output disables Fire OS’s headphone volume limits.

Fire OS plays everything to a USB DAC through Android’s mixer, at one rate for all
apps: 96 kHz with the DAC tested here. With **Direct USB DAC output** on, stereo music
and films go to the DAC at the rate the app plays them, from 44.1 to 192 kHz, without
the mixer. It works for any app that uses `AudioTrack` or OpenSL ES, and needs Cube 3
firmware **PS7718.5826N**. On other builds the switch is unavailable.

## Setup

1. Install the [Zygisk companion](companion.md)
   too. Apps send 16-bit or float audio, and the direct output takes neither: the companion
   opens those tracks as 32-bit. Without it, only the few tracks an app itself sends as 24-
   or 32-bit go direct, and Fire TV AV says so.
2. In Fire TV AV, turn on **Native-rate PCM**, then **Direct USB DAC output** below it.
3. Reboot and wait about a minute before starting playback.

A DAC without 32-bit gets those tracks in the best format it has: 24-bit or 16-bit. With
16-bit music that only leaves out added zeros, so the samples stay the same.

If the DAC doesn't take a track's rate, the track plays through the mixer, as before. So
does multichannel PCM, mixed down to the DAC's channels. HDMI is not affected.

## Volume and remote control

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

## Playback and connection tips

- The DAC gets what the app sends: at 30 of 30, or as line output, every sample is the
  same. That goes for compressed music too, once the app has decoded it. What the app does
  before that isn't changed: Amazon Music resamples songs to 96 or 192 kHz itself.
- While a track plays direct, it has the DAC to itself: other sounds, such as menu
  clicks, are silent. They are back when it pauses or ends.
- If sound from the Cube’s HDMI input breaks up, turn on [HDMI input at 48 kHz](hdmi-input.md).
- An app that starts playing in the first minute or so after a reboot uses the mixer, and
  stays there until it opens a new audio output. Amazon Music keeps the same one for all
  songs, so close the app and open it again.
- A DAC can connect in USB 1.1 mode when you plug it in, where it may offer 16-bit at
  44.1 and 48 kHz only. Music at those rates still goes direct, as 16-bit. Higher rates go
  through the mixer: plug the DAC in again, firmly.
- Don't plug in an E-MU 0404 USB in the first minute or so after a reboot. Some DACs
  can't take many questions right after they are plugged in, and the [startup delay](../reference/usb-tests.md) isn't active yet. Sound then stops until you unplug the DAC, and direct output
  stays off until the next reboot.
- To keep the remote from changing the display's volume, Fire TV AV tells Fire OS's
  equipment control that a hearing aid is connected. Fire OS then handles the volume
  buttons itself. Nothing else on this build uses that state, but Amazon's usage figures
  may count a hearing aid. With volume control off this isn't done. If you use a real
  Bluetooth hearing aid, its state is left alone: Fire TV AV only takes back its own.

[ADB commands](../reference/adb.md#direct-usb-dac-output) · [Driver changes and playback tests](../reference/usb-tests.md)
