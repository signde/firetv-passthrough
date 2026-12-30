#!/system/bin/sh
# The Action button in Magisk: starts the helper if it is not running, then says how it is doing.
umask 077
MODDIR=$(cd "${0%/*}" && pwd) || exit 1
state=/dev/firetv-av-hdcp.state
if [ -e "$MODDIR/disable" ] || [ -e "$MODDIR/remove" ]; then
    echo "Switch the module on in Magisk first."
    exit 1
fi
# Whoever holds the lock for all these tries is running. A script that is ending, or the last
# command of one that was killed, lets go of it sooner. A module that is still loaded stays on trial.
for delay in 0 1 1 1; do
    sleep $delay
    if /data/adb/magisk/busybox flock -n /dev/firetv-av-hdcp.lock /data/adb/magisk/busybox sh -c \
        '[ -d /sys/module/hdcp_guard ] || rm -f "$1"; rm -f "$2"' - "$MODDIR/hdcp-guard.trial" "$state"; then
        /data/adb/magisk/busybox setsid /data/adb/magisk/busybox sh "$MODDIR/hdcp-guard.sh" \
            </dev/null >> "$MODDIR/hdcp-guard.log" 2>&1 &
        break
    fi
done
for try in 1 2 3 4 5 6 7 8 9 10; do
    now=$(cat "$state" 2>/dev/null)
    case "$now" in ''|stopping) sleep 1 ;; *) break ;; esac
done
if [ "$now" = active ]; then
    echo "The helper is running."
else
    echo "The helper is not running (${now:-no answer}). The end of its log:"
    tail -n 5 "$MODDIR/hdcp-guard.log"
    exit 1
fi
