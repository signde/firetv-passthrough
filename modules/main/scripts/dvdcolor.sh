#!/system/bin/sh
# Convert the color of DVDs and other SD video for an HD output. The helper refuses a video driver it does not know.
MODDIR=$1
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/video/verify-device.sh"
verify_video_device || exit 1
[ "$ENABLE_DVD_COLOR" = 1 ] || exit 0
[ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 1
helper=$MODDIR/video/dvdcolor/$FEL_PROFILE/ftav_dvdcolor.ko
[ -f "$helper" ] || { echo "No DVD color helper for $FEL_PROFILE"; exit 1; }
insmod "$helper"
