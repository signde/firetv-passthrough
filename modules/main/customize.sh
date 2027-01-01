#!/system/bin/sh
# Karat requires the generated /system/bin/aparam Magisk overlay.
[ "$BOOTMODE" = true ] || abort "Install from Magisk in Fire OS."
# Before loading any module file: if unpacking stopped early, a missing file would end this script without
# abort, and Magisk would use the unfinished copy after the next reboot.
# Check the complete manifest and packaged defaults before migrating settings.
(
    cd "$MODPATH" &&
    printf '%s\n' '@PAYLOAD_SHA256@  payload.sha256' '@CONFIG_SHA256@  config.sh' | sha256sum -c - &&
    sha256sum -c payload.sha256
) >/dev/null 2>&1 || abort "Module payload checksum mismatch."
. "$MODPATH/verify-firmware.sh"
verify_firmware "$MODPATH" || abort "Unsupported audio libraries."
[ -x /system/bin/aparam ] || abort "Required audio parameter utility is missing."
case "$(getprop ro.product.device)" in
    gazelle)
        mkdir -p "$MODPATH/system/app/FireTVAV" &&
            cp "$MODPATH/bin/FireTVAV.apk" "$MODPATH/system/app/FireTVAV/" ||
            abort "Cannot install the Fire TV AV app."
        mkdir -p "$MODPATH/system/vendor/lib" &&
            cp "$MODPATH/bin/libfiretvav_iecpos.so" "$MODPATH/system/vendor/lib/" ||
            abort "Cannot install the Dolby IEC audio helper."
        ;;
    karat)
        mkdir -p "$MODPATH/system/bin" || abort "Cannot create utility overlay."
        sh "$MODPATH/scripts/patch_karat_aparam.sh" /system/bin/aparam "$MODPATH/system/bin/aparam" ||
            abort "Unsupported Karat utility or overlay patch failed."
        ;;
    *) abort "Supported devices: gazelle and karat only." ;;
esac
set_perm_recursive "$MODPATH" 0 0 0755 0644 || abort "Cannot set module permissions."
set_perm "$MODPATH/scripts/settings-event.sh" 0 0 0755 || abort "Cannot set settings handler permissions."
set_perm "$MODPATH/service.sh" 0 0 0755 || abort "Cannot set service permissions."
set_perm "$MODPATH/bin/frida-inject" 0 0 0700 || abort "Cannot set runtime permissions."
if [ -f "$MODPATH/system/vendor/lib/libfiretvav_iecpos.so" ]; then
    set_perm "$MODPATH/system/vendor/lib/libfiretvav_iecpos.so" 0 0 0644 u:object_r:vendor_file:s0 ||
        abort "Cannot set audio helper permissions."
fi
if [ -f "$MODPATH/system/bin/aparam" ]; then
    set_perm "$MODPATH/system/bin/aparam" 0 2000 0755 || abort "Cannot set overlay permissions."
fi
# An update keeps the user's switches (the Action button's MVC 3D one included) from the installed module.
old=/data/adb/modules/$(sed -n 's/^id=//p' "$MODPATH/module.prop")/config.sh
if [ -f "$old" ] && [ -f "$MODPATH/config.sh" ]; then
    for k in ENABLE_FEL ENABLE_MVC3D ENABLE_MVC3D_APP_DECODER HIDE_AC4_DECODER ENABLE_VC1_DECODER HIDE_REMOTE_PROMPT \
             ENABLE_NATIVE_RATE_PCM ENABLE_USB_DIRECT USB_VOLUME_CONTROL ENABLE_HDMI_INPUT_48K ENABLE_AUDIO_OVERLAY DISABLE_DEBLOCKING ENABLE_TEMPORAL_NR ENABLE_SHARPENING DISABLE_EDGE_SMOOTHING ENABLE_CHROMA_POSITION ENABLE_PROGRESSIVE_BYPASS ENABLE_PROGRESSIVE_BYPASS_1080P ENABLE_COLOR_FILTER_BYPASS \
             ENABLE_HORIZONTAL_CHROMA ENABLE_DVD_COLOR ENABLE_FULL_HDR10_DEPTH ENABLE_FULL_AV1_DEPTH ENABLE_DV_BLACK_LEVEL \
             ENABLE_DV_FILM_LEVELS ENABLE_DV_LEVEL5 ENABLE_DV_LEVEL5_MENU_ZERO ENABLE_DV_LEVEL5_SUBTITLE_ZERO \
             ENABLE_DV_LEVEL5_CROPPED ENABLE_DV_LEVEL6; do
        v=$(sed -n "s/^$k=\([01]\)\$/\1/p" "$old" | tail -n 1)
        [ -z "$v" ] || sed -i "s/^$k=.*/$k=$v/" "$MODPATH/config.sh" || abort "Cannot keep the settings."
    done
    # The volume of a USB DAC has started low already and is the user's; what it was before; and whether the remote was told
    # to leave the display's volume alone (scripts/usb-direct.sh).
    for file in usb-volume usb-volume-before usb-remote; do
        [ ! -f "${old%/*}/$file" ] || cp "${old%/*}/$file" "$MODPATH/$file" || abort "Cannot keep the settings."
    done
fi
# MVC 3D (off by default; the Action button switches it): the SELinux types and rules for its device nodes,
# applied by Magisk early in boot - a live policy change right after boot can crash system_server
# (scripts/mvc3d-access.sh).
if [ "$(getprop ro.product.device)" = gazelle ] && [ -f "$MODPATH/config.sh" ] &&
    [ -f "$MODPATH/video/verify-device.sh" ] && [ -f "$MODPATH/scripts/mvc3d-access.sh" ]; then
    . "$MODPATH/config.sh"
    . "$MODPATH/video/verify-device.sh"
    if [ "$ENABLE_MVC3D" = 1 ] && verify_video_device && [ -f "$MODPATH/video/mvc3d/$FEL_PROFILE/mvc3d.ko" ]; then
        OWNER=$MODPATH
        . "$MODPATH/scripts/mvc3d-access.sh"
        note=$(mvc3d_boot_rules "$MODPATH") || abort "Cannot write the MVC 3D SELinux rules."
        [ -z "$note" ] || ui_print "$note"
    fi
fi
# Do this last: a rejected package must leave existing modules enabled.
. "$MODPATH/scripts/legacy.sh"
disable_legacy_modules /data/adb || abort "Could not disable legacy modules. Installation cancelled."
ui_print "Verified $FIRMWARE_PROFILE. Installing Dolby and DTS passthrough together."
ui_print "Old Dolby/DTS/video modules, if present, are disabled. Reboot before playback."
ui_print "Gazelle FEL requires a separately verified kernel; Karat is audio-only."
ui_print "Allow about a minute after reboot. Disable/remove and reboot to undo."
