#!/system/bin/sh
# Magisk displays script output. Read the Cube remote directly for the menu choice.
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
    echo "These settings are only for the Fire TV Cube 3rd gen."
    exit 0
fi
# Ignore a second Action window so one remote press cannot toggle a setting twice.
exec 8<"$MODDIR" || exit 1
flock -n 8 || { echo "Another Fire TV AV action is open."; exit 1; }
. "$CFG" || exit 1
state_label() {
    if [ "$1" = 1 ]; then echo ON; else echo OFF; fi
}
choose_setting() (
    # The timeout watchdog can outlive its reader. Only the action owns this lock.
    exec 8<&-
    dir=$(mktemp -d "${TMPDIR:-/dev}/firetv-av-action.XXXXXX") || exit 1
    reader=
    trap 'if [ -n "$reader" ]; then kill "$reader" 2>/dev/null; wait "$reader" 2>/dev/null; fi
          rm -f "$dir/keys"; rmdir "$dir"' EXIT
    mkfifo "$dir/keys" || exit 1
    timeout 30 getevent -ql > "$dir/keys" &
    reader=$!
    while read -r device type key value; do
        [ "$type" = EV_KEY ] && [ "$value" = DOWN ] || continue
        case "$key" in
            KEY_LEFT|BTN_DPAD_LEFT)  echo mvc; return 0 ;;
            KEY_RIGHT|BTN_DPAD_RIGHT) echo ac4; return 0 ;;
            KEY_BACK|KEY_ESC|KEY_HOME|KEY_HOMEPAGE) return 0 ;;
        esac
    done < "$dir/keys"
    wait "$reader"
    status=$?
    reader=
    case "$status" in 0|124|143) return 0 ;; *) return 1 ;; esac
)
echo "Press a direction on the remote to toggle one setting:"
echo "  LEFT    Blu-ray 3D (MVC)       $(state_label "$ENABLE_MVC3D")"
echo "  RIGHT   Hide AC-4 decoder      $(state_label "$HIDE_AC4_DECODER")"
echo "Back or no choice for 30 seconds cancels."
choice=$(choose_setting) || { echo "Could not read the remote."; exit 1; }
case "$choice" in
    ac4)
        case "$HIDE_AC4_DECODER" in
            0) next=1 ;;
            1) next=0 ;;
            *) echo "Missing or invalid Hide AC-4 decoder setting."; exit 1 ;;
        esac
        sed -i "s/^HIDE_AC4_DECODER=$HIDE_AC4_DECODER\$/HIDE_AC4_DECODER=$next/" "$CFG" &&
            grep -qx "HIDE_AC4_DECODER=$next" "$CFG" || { echo "Cannot change $CFG."; exit 1; }
        echo "Hide AC-4 decoder is set to $(state_label "$next"). Reboot the Cube to apply."
        exit 0
        ;;
    mvc) ;;
    *) echo "No settings changed."; exit 0 ;;
esac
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
