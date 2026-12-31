# Full AV1 bit depth

**Cube 3 · PS7718.5826N** · Off by default · Applies from the next video

AV1 video can have 8 or 10 bits. At 4K, Fire OS shows all 10. At 1080p it rounds
them to 8, which can make smooth areas such as skies look banded.

## Setup

In **Fire TV AV**, select **Full AV1 bit depth**. The next video uses it, without
a reboot. The player needs no changes.

It works for full-screen video that uses the Cube’s own AV1 decoder. Video that an
app draws into its own window, such as a preview in a menu, stays as it is. So does
video in a player’s tunneled playback mode.

Fire OS sometimes shows full-screen video the same way as an app’s window. That video
keeps 8 bits. In our tests, this happened in most starts of a 60 fps video and never
at 24 fps.

## Cause

The decoder stores each picture compressed, with all its bits. Fire OS shows that
one at 4K. At 1080p it asks the decoder’s driver for an uncompressed copy, which has
only 8 bits, and shows the copy.

The helper changes that request when a video starts: if its pictures go straight to
the TV layer, 1080p is shown the same way as 4K. Apps that draw the video themselves
need the uncompressed copy, so their request stays. Before it changes anything, the
helper checks that the driver is the one it knows.

## Results

Measured on a Cube 3 with test videos, by reading the picture just before the
HDMI output and comparing it with the decoded file:

| 1080p AV1 | Fire OS | Full AV1 bit depth |
| --- | --- | --- |
| 10-bit: identical brightness pixels | 74 % | 100 % |
| 10-bit: identical color pixels | 81 % | 99 % |
| 8-bit: identical brightness pixels | 100 % | 100 % |
| Color position | half a line too high | exact |

Some AV1 video keeps its film grain apart, and the player adds it back. In our test
video, Fire OS added that grain twice at 1080p. With the option on, it is added once.
The color of such video then sits about half a pixel to the side.
