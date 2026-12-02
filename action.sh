#!/system/bin/sh
# Magisk's Action button: MVC 3D (Blu-ray 3D frame packing) on or off, kept in config.sh (also across
# updates), and effective now: switched on, the helper is loaded; switched off while no player uses it, it is
# unloaded and the MVC decoder's permissions put back. Nothing else is changed: no display, no HDMI, no player.
MODDIR=${0%/*}
CFG=$MODDIR/config.sh
V=$MODDIR/video
# the loader (video/mvc3d-service.sh) holds this lock while it runs: at boot it waits for the system
LOCK=${MVC3D_LOCK:-/dev/firetv_mvc3d_start.lock}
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
    if [ ! -x "$BB" ]; then
        [ -d /sys/module/mvc3d ] || exit 0
        . "$MODDIR/scripts/mvc3d-access.sh"
        mvc3d_switch_off "$MODDIR"
        exit 0
    fi
    # Under the loader's lock (busybox flock holds it while the command runs; the loader takes it with -n and
    # exits when it is held): a loader still running is done first - it reads the setting at each step and
    # stops, or, already past its last check, loads the helper - then what is left is unloaded. At most 5 min:
    # the loader's longest wait for the system at boot.
    i=0
    failed=0
    until "$BB" flock -n "$LOCK" sh -c 'OWNER=$1; . "$1/scripts/mvc3d-access.sh" && mvc3d_switch_off "$1"' sh "$MODDIR"; do
        if loader_running; then
            failed=0
            [ "$i" -gt 0 ] || echo "Waiting for the helper to finish starting..."
        elif [ "$failed" -ge 1 ]; then
            # (the lock was free twice: the switch-off itself failed)
            echo "It could not be switched off now: it is not loaded after the next reboot."
            exit 1
        else
            failed=1
        fi
        i=$((i + 1))
        if [ "$i" -gt 600 ]; then
            echo "The helper is still starting: it is not loaded after the next reboot."
            exit 0
        fi
        sleep 0.5
    done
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
