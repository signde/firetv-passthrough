#!/system/bin/sh
# Show 1080p AV1 with all 10 bits, not 8. The helper leaves video alone if the decoder driver is not the one it knows.
MODDIR=$1
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/video/verify-device.sh"
verify_video_device || exit 1
[ "$ENABLE_FULL_AV1_DEPTH" = 1 ] || exit 0
[ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 1
helper=$MODDIR/video/av1/$FEL_PROFILE/ftav_av1.ko
[ -f "$helper" ] || { echo "No AV1 helper for $FEL_PROFILE"; exit 1; }
insmod "$helper"
