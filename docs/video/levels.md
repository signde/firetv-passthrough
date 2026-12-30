# Restore Dolby Vision levels

**Cube 3 · PS7718.5826N** · Off by default · Applies immediately

On a Cube 3 running PS7718, select **Restore DV levels** in **Fire TV AV**. It takes
effect at once and defaults to off.

A Dolby Vision film carries metadata in numbered levels, such as the colorist's trims
for dimmer displays (level 2, or level 8 in CM4.0 films) and where the black bars are
(level 5). Fire OS writes this metadata again before it goes to the display and leaves
out levels 4, 5, 6 and 11, the level 2 trims of a CM4.0 film and any level 8 trims
beyond three. It leaves out or changes a CM2.9 film's level 2 trims. This option puts
the film's own levels back. It applies when the display does the Dolby Vision
processing (display-led). What the display does with them is up to the display.

## Options and defaults

- **Level 5 (black bars)**, on: sends the film's level 5. Off sends zeros.
- **Clear level 5 for menus** and **Clear level 5 for subtitles**, on: send zeros
  while one is on screen, so the display can show it in the black bars. The player
  [reports them](../DV-LEVELS-INTERFACE.md). While an app that doesn't is on screen,
  either option keeps level 5 at zero. Both also clear the bars added for cropped
  video, so these two options show while either kind of level 5 is on.
- **Auto level 5 for cropped video**, on: adds the black bars around cropped video,
  such as 3840x1600, so they stay dark. Turn it off if your display crops or shifts
  the picture.
- **Level 6 (HDR10 values)**, off: also sends the film's HDR10 brightness values.

The rules are those of p3i's CoreELEC kernel and Kodi. Like p3i, it leaves out a
film's level 8 trims that are not as long as the first one, because they make some
displays go black. Metadata it doesn't understand goes out as Fire OS wrote it.
