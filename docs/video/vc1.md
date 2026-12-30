# VC-1 hardware decoding

**Cube 3 · PS7718.5826N** · Off by default · Reboot to apply

VC-1 is the video format of many older Blu-rays. The Cube 3 has a hardware
decoder for it, but Fire OS hides it from apps. A player then has to skip the
video, use a slow software decoder or ask its server to convert it.

## Setup

In **Fire TV AV**, select **Enable VC-1 decoder**, then reboot. This setting
defaults to off. Players that check the Cube’s decoder list can then play VC-1
directly, up to 1080p. A player that leaves out VC-1 on its own needs its own
update. For smooth video from MKV files, it also has to give the decoder the
frame rate and each picture’s display time.

## Firmware checks

Fire OS’s media libraries do not know the format, so listing the decoder is
not enough. At startup, the module makes copies of four libraries, changes a few
bytes in the entry for a still image format that no Cube decoder uses, and puts
the copies over the originals until the next reboot. Nothing on the system
partition changes. This works on PS7718.5826N, the build it was tested on. The
module checks the build and every library first. On any other build it changes
nothing, and the app shows **Unavailable on this Fire OS build**.

## Recovery

If Fire OS does not finish starting with the option on, unplug the Cube and plug
it in again. The module then leaves the decoder hidden, and the app shows
**Could not start**.
