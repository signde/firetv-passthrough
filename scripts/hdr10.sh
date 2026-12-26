#!/system/bin/sh
# Send HDR10 and HLG over HDMI with 12 bits, not 8. The helper refuses an HDMI driver it does not know.
MODDIR=$1
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/video/verify-device.sh"
verify_video_device || exit 1
[ "$ENABLE_FULL_HDR10_DEPTH" = 1 ] || exit 0
[ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 1
helper=$MODDIR/video/hdr10/$FEL_PROFILE/ftav_hdr10.ko
[ -f "$helper" ] || { echo "No HDR10 helper for $FEL_PROFILE"; exit 1; }
insmod "$helper"
