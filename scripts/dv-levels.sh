#!/system/bin/sh
# Send the film's own Dolby Vision levels to the TV. The helper refuses a Dolby library it does not know.
MODDIR=$1
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/video/verify-device.sh"
verify_video_device || exit 1
[ "$ENABLE_DV_FILM_LEVELS" = 1 ] || exit 0
[ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 1
helper=$MODDIR/video/dvlevels/$FEL_PROFILE/ftav_dvlevels.ko
[ -f "$helper" ] || { echo "No Dolby Vision levels helper for $FEL_PROFILE"; exit 1; }
insmod "$helper" level5="${ENABLE_DV_LEVEL5:-1}" level5_osd="${ENABLE_DV_LEVEL5_MENU_ZERO:-1}" \
    level5_cropped="${ENABLE_DV_LEVEL5_CROPPED:-1}" level6="${ENABLE_DV_LEVEL6:-0}"
