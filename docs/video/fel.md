# Dolby Vision FEL

**Cube 3 · [FEL firmware](../start/firmware.md)** · Enabled by default · Requires a compatible player

For Profile 7 Full Enhancement Layer (FEL), use a Dolby Vision display and an HDMI path that reports Dolby Vision to the Cube. Play the original stream. Video transcoding removes the enhancement layer.

On Cube 3, a compatible player supplies both layers of the Profile 7 stream. The Cube
decodes the layers in hardware and combines them in the Dolby Vision composer. See [compatible players](../players/index.md) and the [player interface](../FEL-INTERFACE.md).

You can install the player before or after the module. Once the module is running,
the player needs neither a root grant nor another reboot. To use audio passthrough
alone, set `ENABLE_FEL=0` in `/data/adb/modules/firetv_passthrough/config.sh` and reboot.

## Verification

A Dolby Vision badge alone does not confirm FEL composition. Check the [helper status](../help/index.md) and use a [supported test pattern](../help/video.md).
