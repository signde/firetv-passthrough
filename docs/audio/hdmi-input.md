# HDMI input with a USB DAC

**Cube 3 · PS7718.5826N** · Off by default · Reboot to apply

Turn this on if the sound of a device on the Cube’s HDMI input breaks up or goes
missing with a USB DAC. Fire OS then opens the HDMI input at 8 kHz, although it
delivers 48 kHz, and most of the sound is lost.

## Setup

In **Fire TV AV**, select **HDMI input at 48 kHz**, then reboot. It works with
[direct USB DAC output](usb-dac.md) on or off, and doesn’t need native-rate PCM
or the companion. The HDMI input itself always plays through Android’s mixer.

Sound that goes to your display or receiver over HDMI is not affected: Fire OS
already uses 48 kHz there.

## Cause

Fire OS lists the HDMI input and the microphone of a Bluetooth headset as one kind
of input, with the rates 8, 16 and 48 kHz. Android compares those with the rate it
has for the output, and takes the first one if that rate isn’t there. With a USB DAC
it often isn’t: the mixer runs at up to 96 kHz, and with direct USB output on, Android
has the DAC’s lowest rate, 44.1 kHz.

At startup, the module puts a changed copy of Fire OS’s audio list over the
original. In the copy the HDMI input has an entry of its own, with 48 kHz only. The
entry of the headset’s microphone stays as it was. The change is gone after a
reboot, and nothing on the system partition changes. The module checks the build and
the list first. On any other build it changes nothing, and the app shows
**Unavailable on this Fire OS build**.

## Black picture

The HDMI input needs Amazon’s Live TV app. If you disabled `com.amazon.tv.livetv`,
the picture stays black until you enable it again.

[ADB commands](../reference/adb.md#hdmi-input-at-48-khz)
