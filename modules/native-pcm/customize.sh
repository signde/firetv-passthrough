#!/system/bin/sh
# Fire TV AV's Zygisk companion: a separate module, so Magisk skipping it with Zygisk off leaves Fire TV AV running.
[ "$BOOTMODE" = true ] || abort "Install from Magisk in Fire OS."
[ "$(getprop ro.product.device)" = gazelle ] || abort "Fire TV Cube 3 only."
[ "$(getprop ro.build.version.sdk)" = 28 ] || abort "Fire OS 7 (Android 9) only."
# Check the complete manifest and packaged defaults before migrating settings.
(
    cd "$MODPATH" &&
    printf '%s\n' '@PAYLOAD_SHA256@  payload.sha256' '@CONFIG_SHA256@  config.sh' | sha256sum -c - &&
    sha256sum -c payload.sha256
) >/dev/null 2>&1 || abort "Module payload checksum mismatch."
set_perm_recursive "$MODPATH" 0 0 0755 0644 || abort "Cannot set module permissions."
set_perm "$MODPATH/post-fs-data.sh" 0 0 0755 || abort "Cannot set boot script permissions."
# An update keeps the installed module's settings.
old=/data/adb/modules/$(sed -n 's/^id=//p' "$MODPATH/module.prop")/config.sh
if [ -f "$old" ] && [ -f "$MODPATH/config.sh" ]; then
    for name in MONO_MOVIE_CENTER HIRES_HANDOFF; do
        v=$(sed -n "s/^$name=\([01]\)\$/\1/p" "$old" | tail -n 1)
        [ -z "$v" ] || sed -i "s/^$name=.*/$name=$v/" "$MODPATH/config.sh" || abort "Cannot keep the settings."
    done
fi
[ "$(/data/adb/magisk/magisk --sqlite "SELECT value FROM settings WHERE key='zygisk'" 2>/dev/null)" = value=1 ] ||
    ui_print "Zygisk is off. Magisk skips this module until you turn Zygisk on in its settings and reboot."
grep -qx 'ENABLE_NATIVE_RATE_PCM=1' /data/adb/modules/firetv_passthrough/config.sh 2>/dev/null ||
    ui_print "Turn on Native-rate PCM in Fire TV AV too. This module does nothing without it."
ui_print "Reboot to apply."
