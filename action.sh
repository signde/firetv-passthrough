#!/system/bin/sh
# Magisk's Action button: MVC 3D (Blu-ray 3D frame packing) on or off, kept in config.sh (also across
# updates). Takes effect after a reboot. Nothing else is changed here: no display, no HDMI, no player.
MODDIR=${0%/*}
CFG=$MODDIR/config.sh
if [ "$(getprop ro.product.device)" != gazelle ]; then
    echo "MVC 3D is only for the Fire TV Cube 3rd gen."
    exit 0
fi
. "$CFG"
was=$(cat "$MODDIR/video/mvc3d-status.txt" 2>/dev/null)
if [ "$ENABLE_MVC3D" = 1 ]; then
    sed -i 's/^ENABLE_MVC3D=.*/ENABLE_MVC3D=0/' "$CFG" || { echo "Cannot change $CFG."; exit 1; }
    rm -f "$MODDIR/sepolicy.rule"
    echo "MVC 3D (Blu-ray 3D) is now OFF."
    echo "Reboot: the helper is not loaded and the MVC decoder keeps its own permissions."
else
    . "$MODDIR/video/verify-device.sh"
    if ! verify_video_device || [ ! -f "$MODDIR/video/mvc3d/$FEL_PROFILE/mvc3d.ko" ]; then
        echo "MVC 3D is not available for this Fire OS build."
        exit 0
    fi
    sed -i 's/^ENABLE_MVC3D=.*/ENABLE_MVC3D=1/' "$CFG" || { echo "Cannot change $CFG."; exit 1; }
    OWNER=$MODDIR
    . "$MODDIR/scripts/mvc3d-access.sh"
    mvc3d_boot_rules "$MODDIR" || echo "SELinux rules not written: the loader applies them after boot."
    echo "MVC 3D (Blu-ray 3D) is now ON."
    echo "Reboot to load the helper; 3D-capable players then offer Blu-ray 3D."
fi
[ -z "$was" ] || echo "(helper status until the reboot: $was)"
