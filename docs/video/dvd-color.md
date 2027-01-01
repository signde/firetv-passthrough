# DVD colors

**Cube 3 · PS7718.5826N** · Off by default · Applies at once

DVDs and other SD video store color with a different formula than HD video. Fire OS
sends the values to an HD or 4K display without converting them, so reds and greens
come out off. This option converts them.

## Setup

In **Fire TV AV**, open **Picture filters** and select **Correct DVD colors**. It
works at once, also for a video that is already playing. The player needs no changes.

The correction works in any app. It applies to SDR video tagged BT.601 at any
source resolution, including HD. If the video has no color tag, the correction
applies only when the picture is less than 1280 pixels wide and at most 576 lines high.

Untagged HD video, video tagged BT.709, HDR, Dolby Vision, full-range video and
the HDMI input stay unchanged. The correction also stays off when the Cube
outputs 480p or 576p. At 480p the Cube tells the display that the color is SD,
and the display converts it.

## Cause

From 720 lines up, Fire OS tells the display that the signal uses the HD formula
(BT.709). The video driver has the conversion from BT.601 but applies it only on older
chips. On the Cube 3 that step is missing.

The chip has a color matrix for the video, before menus and subtitles are added. The
helper puts the conversion in there and takes it out again for any other video. If a
contrast setting uses the same matrix, the helper keeps it. If it finds anything else
there, it changes nothing. It checks the driver first and refuses one it does not know.

The red, green and blue of the DVD system differ slightly from those of HD. A matrix
can’t correct that, so a small difference stays, more for NTSC than for PAL.
