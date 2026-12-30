# Hide the missing remote prompt

**Cube 3** · Off by default · Applies at startup

**Hide missing-remote prompt** is off by default. Turn it on before restarting a
Cube you use without a Fire TV remote. Fire OS skips the automatic pairing
prompt at startup. You can still pair a remote from Fire TV Settings. Turning
the option off restores the previous Fire OS setting. Disabling or removing
the module and rebooting also restores normal startup behavior. Credit to Javs
for identifying the Fire OS property in [Tesseract VP](https://www.avsforum.com/posts/65052569/).

You can also set `HIDE_REMOTE_PROMPT=1` in
`/data/adb/modules/firetv_passthrough/config.sh` over ADB and reboot.
Set it back to `0` and reboot to restore the automatic prompt.
