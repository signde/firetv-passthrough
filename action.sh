#!/system/bin/sh
# Magisk's Action button: MVC 3D (Blu-ray 3D frame packing) on or off, kept in config.sh (also across
# updates), and effective now: switched on, the helper is loaded; switched off while no player uses it, it is
# unloaded and the MVC decoder's permissions put back. Nothing else is changed: no display, no HDMI, no player.
MODDIR=${0%/*}
CFG=$MODDIR/config.sh
V=$MODDIR/video
# the loader (video/mvc3d-service.sh) holds this lock while it runs: at boot it waits for the system
LOCK=/dev/firetv_mvc3d_start.lock
BB=${MAGISK_BUSYBOX:-/data/adb/magisk/busybox}
loader_running() {
    [ -x "$BB" ] && ! "$BB" flock -n "$LOCK" true 2>/dev/null
}
if [ "$(getprop ro.product.device)" != gazelle ]; then
    echo "MVC 3D is only for the Fire TV Cube 3rd gen."
    exit 0
fi
. "$CFG"
OWNER=$MODDIR
if [ "$ENABLE_MVC3D" = 1 ]; then
    sed -i 's/^ENABLE_MVC3D=.*/ENABLE_MVC3D=0/' "$CFG" || { echo "Cannot change $CFG."; exit 1; }
    rm -f "$MODDIR/sepolicy.rule"
    echo "MVC 3D (Blu-ray 3D) is now OFF."
    if loader_running; then
        # (it reads the setting at every step: it stops, and unloads what it loaded)
        echo "The helper was still starting: it stops there and stays off."
        exit 0
    elif [ ! -d /sys/module/mvc3d ]; then
        exit 0
    elif ! grep -q 'client no, stopped, decoder none' /sys/kernel/debug/mvc3d/hw_stats 2>/dev/null; then
        echo "A player is using it now: it stays loaded until the next reboot."
    else
        . "$MODDIR/scripts/mvc3d-access.sh"
        chmod 000 /dev/mvc3dhw 2>/dev/null
        if rmmod mvc3d; then
            # (ueventd may not unlink a node with the module's SELinux type: removed here)
            rm -f /dev/mvc3dhw
            unprovision_mvc3d_decoder_access >> "$V/mvc3d.log" 2>&1 ||
                echo "The decoder's permissions come back at the next reboot."
            echo DISABLED > "$V/mvc3d-status.txt"
            echo "Unloaded; the MVC decoder has its own permissions again. No reboot needed."
        else
            chmod 666 /dev/mvc3dhw 2>/dev/null
            echo "It could not be unloaded now: it is gone after the next reboot."
        fi
    fi
else
    . "$MODDIR/video/verify-device.sh"
    if ! verify_video_device || [ ! -f "$V/mvc3d/$FEL_PROFILE/mvc3d.ko" ]; then
        echo "MVC 3D is not available for this Fire OS build."
        exit 0
    fi
    sed -i 's/^ENABLE_MVC3D=.*/ENABLE_MVC3D=1/' "$CFG" || { echo "Cannot change $CFG."; exit 1; }
    . "$MODDIR/scripts/mvc3d-access.sh"
    mvc3d_boot_rules "$MODDIR" || echo "SELinux rules for the next boots not written: the loader applies them."
    echo "MVC 3D (Blu-ray 3D) is now ON, and stays on until switched off here."
    if [ -d /sys/module/mvc3d ]; then
        echo "The helper is already running."
    elif loader_running || [ "$(getprop sys.boot_completed)" != 1 ]; then
        echo "It starts once the system has started."
    else
        echo "Starting the helper..."
        "$BB" sh "$V/mvc3d-service.sh" "$V" > "$V/mvc3d.log" 2>&1
        s=$(cat "$V/mvc3d-status.txt" 2>/dev/null)
        case "$s" in
            READY*) echo "Ready: no reboot needed. 3D-capable players now offer Blu-ray 3D." ;;
            *) echo "It did not start now ($s): a reboot starts it." ;;
        esac
    fi
fi
