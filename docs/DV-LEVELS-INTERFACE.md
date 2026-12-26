# Menus, subtitles and Dolby Vision level 5 on the Fire TV Cube (3rd gen)

Level 5 of a film's Dolby Vision metadata says where the black bars are. Some displays then blank the bars, with any menu or subtitle on them. So **Restore DV levels** can send zeros while something is on screen: **Clear level 5 for menus** and **Clear level 5 for subtitles** in Fire TV AV, both on.

The module can't see this by itself. An app's window usually stays on the graphics layer during the whole film, also with nothing on it. The player knows. Kodi in p3i's CoreELEC tells the video driver the same way (`dolby_vision_xbmc_osd` and `dolby_vision_subtitles`).

## Player protocol, version 1

Fire TV AV exposes one write-only character device, `/dev/ftav_dvlevels`, to Android apps while **Restore DV levels** is loaded. It is absent otherwise. It uses the same SELinux type as `/dev/dvfel` and `/dev/ftav_chroma`, so the FEL helper has to be on.

Open it for writing with close-on-exec and no creation flag when the player comes on screen. Write both bytes in one call, once at the start and again on each change:

| Byte offset | Value |
| --- | --- |
| 0 | Protocol version 1 |
| 1 | What is visible now: 1 for controls, a menu or a dialog, 2 for a subtitle, 3 for both, 0 for neither |

Close it when the player leaves the screen. The kernel does that too when the app ends. If the device is absent or a write fails, continue normal playback.

Reporting is a promise: after the first write, level 5 goes out whenever the app says nothing is visible. An app that never writes gets zeros while either option is on. If several apps report, one that shows something is enough.

A change takes effect at the next refresh of the screen, also while the film is paused. The switches in Fire TV AV decide what counts. The player doesn't need to read them.

## Verification

`/sys/module/ftav_dvlevels/parameters/shown` holds the sum of 1 (menu), 2 (subtitle) and 4 (an app reports). `rebuilt` counts changes that made the driver send the metadata again, and `bars_sent` the pictures sent with level 5.
