# Dolby Vision brightness

**Cube 3 · PS7718.5826N** · Off by default · Applies immediately

On a Cube 3 running PS7718, select **Correct Dolby Vision brightness** in **Fire TV
AV**. It takes effect at once and defaults to off.

The Cube sends Dolby Vision slightly too dark. Black is right and bright parts are
almost right, but near black the error is larger: about 11% at 0.002 nits, 6% at
0.02 nits and 1% at 1 nit. This option corrects it. HDR10 and SDR don't have the
error and aren't touched.

It applies when the display does the Dolby Vision processing (display-led). Thanks
to v-lix, who found and measured this on another Amlogic chip, and to p3i, whose
CoreELEC kernel carries the first correction. The amounts here were measured on a
Cube 3.
