#!/system/bin/sh
# Correct the brightness of Dolby Vision output. The helper refuses a Dolby library it does not know.
MODDIR=$1
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/video/verify-device.sh"
verify_video_device || exit 1
[ "$ENABLE_DV_BLACK_LEVEL" = 1 ] || exit 0
[ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 1
helper=$MODDIR/video/dvblack/$FEL_PROFILE/ftav_dvblack.ko
[ -f "$helper" ] || { echo "No Dolby Vision brightness helper for $FEL_PROFILE"; exit 1; }
insmod "$helper"
