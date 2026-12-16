#!/system/bin/sh
# Before zygote starts: the library loads into apps only while Native-rate PCM over HDMI is on in Fire TV AV. It
# reads the marker when each app starts, so a change applies at the next boot, as Fire TV AV's own does.
MODDIR=${0%/*}
FTAV=/data/adb/modules/firetv_passthrough
if grep -qx 'ENABLE_NATIVE_RATE_PCM=1' "$FTAV/config.sh" 2>/dev/null && [ ! -e "$FTAV/disable" ] &&
    [ ! -e "$FTAV/remove" ]; then
    touch "$MODDIR/active"
else
    rm -f "$MODDIR/active"
fi
