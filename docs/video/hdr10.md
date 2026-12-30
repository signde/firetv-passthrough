# Full HDR10 and HLG bit depth

**Cube 3 · PS7718.5826N** · Off by default · Applies immediately

On a Cube 3 running PS7718, select **Full HDR10 bit depth** in **Fire TV AV**. It
takes effect at once and defaults to off.

For a Dolby Vision display, Fire OS picks the 8-bit 4:4:4 HDMI format that Dolby
Vision needs and keeps it for everything. HDR10 and HLG are then rounded to 8 bits
on their way out, with dithering to hide the steps. With this option on, they go
out as 4:2:2 with 12 bits and that last rounding is skipped. Dolby Vision and SDR
keep the format Fire OS chose, and so does everything on a display that does not
accept 4:2:2. Films are 4:2:0, so 4:2:2 loses no color detail.

The option changes only this last step. It cannot bring back what an app or the
film has already lost. All 10 bits of HDR10 then reach the HDMI output, measured on
a Cube 3 with a test video. Because Fire OS already dithers, expect a subtle
difference: slightly cleaner gradients, not a cure for banding that is in the film.
