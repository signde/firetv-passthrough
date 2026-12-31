#!/system/bin/sh
# Put the color of compressed video in the right place sideways. The helper refuses a video driver it does not know.
MODDIR=$1
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/video/verify-device.sh"
verify_video_device || exit 1
[ "$ENABLE_HORIZONTAL_CHROMA" = 1 ] || exit 0
[ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 1
helper=$MODDIR/video/hchroma/$FEL_PROFILE/ftav_hchroma.ko
[ -f "$helper" ] || { echo "No horizontal chroma helper for $FEL_PROFILE"; exit 1; }
insmod "$helper"
