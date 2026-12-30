# Developer Tools audio overlay

**Cube 3** · Off by default · Applies immediately

If the video panel updates but the audio panel stays blank or stuck, try this
option on a Cube 3 with Amazon System Status Monitor 5.01. Turn on **Developer Tools
audio overlay** in Fire TV AV. Then open Amazon's Developer Tools Menu and turn
on [Advanced Options](https://developer.amazon.com/docs/fire-tv/developer-tools#advanced_options).
The Fire TV AV option defaults to off. You can change it without rebooting.
When you turn off Advanced Options, Fire TV AV detaches within a few seconds.
A small watcher checks the switch every three seconds so the audio readout
returns when you turn Advanced Options back on. Turn off the Fire TV AV
option to stop the watcher too.

## Reading the panel

For direct passthrough, `DD out (5.1)` means Android reports a 5.1 Dolby Digital
output track. The channel layout can differ from the source or the receiver's
speaker configuration. A tilde marks a bitrate estimate from compressed bytes
sent over the last few seconds. For example, a 640 kbps DD+ track read about
636 to 642 kbps in testing. Allow a few updates after starting or seeking.

When an app decodes to PCM, the panel uses the active player's decoder details
when available. A player that packs its own IEC 61937 stream can hide the codec
and channel layout. The panel shows `N/A` when it cannot determine a bitrate.
