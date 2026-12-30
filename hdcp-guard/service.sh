#!/system/bin/sh
umask 077
MODDIR=${0%/*}
(
    until [ "$(getprop sys.boot_completed)" = 1 ]; do sleep 2; done
    exec /data/adb/magisk/busybox sh "$MODDIR/hdcp-guard.sh"
) </dev/null > "$MODDIR/hdcp-guard.log" 2>&1 &
