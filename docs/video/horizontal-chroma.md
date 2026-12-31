# Horizontal chroma position

**Cube 3 · PS7718.5826N** · Off by default · Applies from the next video

Video stores one color sample for every two pixels in a line. For some video, Fire
OS shows the color half a pixel too far to the right. This option puts it back.

## Setup

In **Fire TV AV**, open **Picture filters** and select **Horizontal chroma
position**. The next video uses it, without a reboot. The player needs no changes.

It makes a difference for video that goes to the TV layer the way the decoder
stored it, compressed:

- 4K SDR and HDR10 with [Bypass deinterlacing for 4K](chroma.md) on
- 4K AV1 with film grain, which never goes through the deinterlacer

Other video, Dolby Vision included, stays as it is.

## Cause

Each color sample belongs to the left one of two pixels. The pixel on the right lies
halfway to the next sample, so it needs a blend of the two. The Cube’s video layer can
do that, or repeat the left sample. For uncompressed pictures, the driver repeats only
during Dolby Vision, where it makes no difference. For compressed pictures it always
repeats, which moves the color half a pixel to the right.

The helper changes that one setting as the driver writes it, unless Dolby Vision is on.
It checks the driver first and refuses one it does not know. p3i’s CoreELEC does the
same.

Video that says its color lies in the middle between the two pixels is an exception.
That is rare, and this option does not look at it.

## Results

Measured on a Cube 3 with test videos, by reading the picture just before the
HDMI output and comparing it with the decoded file:

| 4K, with the deinterlacer bypass on | Fire OS | Horizontal chroma position |
| --- | --- | --- |
| HDR10 | 0.51 pixel too far right | exact |
| AV1 HDR10 | 0.50 pixel too far right | exact |
| Dolby Vision (single layer) | exact | exact |

“Exact” means within 0.02 pixel. It stayed so after skips and for HDR10 started right
after Dolby Vision.
