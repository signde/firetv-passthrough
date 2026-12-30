# How Fire TV AV works

The Dolby component restores HDMI bypass after boot, wake, and service restarts.
On both devices, bypass stays active during display refresh-rate changes. The DTS
component packs the HD stream into IEC 61937 bursts in memory. The audio services
respond to startup and playback events without polling HDMI while idle.

On Karat, Magisk overlays a copy of the device’s own audio utility to correct a
crash on exit. The module uses the installed vendor audio libraries and player
APKs. The FEL helpers are built from the included kernel-module sources. Frida
runs on the device without ADB or a computer and captures no audio.

## Player interfaces

- [FEL playback](../FEL-INTERFACE.md)
- [Chroma corrections](../CHROMA-INTERFACE.md)
- [Dolby Vision menus and subtitles](../DV-LEVELS-INTERFACE.md)
- [Blu-ray 3D](../MVC3D-INTERFACE.md)
