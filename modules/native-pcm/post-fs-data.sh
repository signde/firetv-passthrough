#!/system/bin/sh
# Before zygote starts: the library loads into apps only while Native-rate PCM is on in Fire TV AV. It
# reads the marker when each app starts, so a change applies at the next boot, as Fire TV AV's own does.
MODDIR=${0%/*}
FTAV=/data/adb/modules/firetv_passthrough
if grep -qx 'ENABLE_NATIVE_RATE_PCM=1' "$FTAV/config.sh" 2>/dev/null && [ ! -e "$FTAV/disable" ] &&
    [ ! -e "$FTAV/remove" ]; then
    touch "$MODDIR/active"
else
    rm -f "$MODDIR/active"
fi
# Direct USB output: tracks for a USB DAC open as 32-bit, which a DAC takes, instead of float. Only if Fire TV AV has put
# that output in place at this boot, which it does on tested Fire OS builds only. If it starts after this script, it sets
# or removes the marker itself (usb_direct_companion in its scripts/usb-direct.sh).
if [ -e "$MODDIR/active" ] && grep -qx 'ENABLE_USB_DIRECT=1' "$FTAV/config.sh" &&
    grep -q 'name="usb_device direct"' /vendor/etc/usb_audio_policy_configuration.xml 2>/dev/null; then
    touch "$MODDIR/usb-direct"
else
    rm -f "$MODDIR/usb-direct"
fi
