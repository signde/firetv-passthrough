#!/system/bin/sh
# Send the film's own Dolby Vision levels to the display. The helper refuses a Dolby library it does not know.
MODDIR=$1
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/video/verify-device.sh"
verify_video_device || exit 1
[ "$ENABLE_DV_FILM_LEVELS" = 1 ] || exit 0
[ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 1
helper=$MODDIR/video/dvlevels/$FEL_PROFILE/ftav_dvlevels.ko
[ -f "$helper" ] || { echo "No Dolby Vision levels helper for $FEL_PROFILE"; exit 1; }
insmod "$helper" level5="${ENABLE_DV_LEVEL5:-1}" level5_osd="${ENABLE_DV_LEVEL5_MENU_ZERO:-1}" \
    level5_subt="${ENABLE_DV_LEVEL5_SUBTITLE_ZERO:-1}" \
    level5_cropped="${ENABLE_DV_LEVEL5_CROPPED:-1}" level6="${ENABLE_DV_LEVEL6:-0}" || exit 1
# Let players report their menus and subtitles (docs/DV-LEVELS-INTERFACE.md). As in chroma.sh this uses the player
# device policy of the FEL loader, which can come later. Without it, level 5 stays zero while either option is on.
[ "$ENABLE_FEL" = 1 ] || exit 0
(
    node=/dev/ftav_dvlevels
    for attempt in $(seq 1 120); do
        [ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 1
        if [ -c "$node" ] && ls -Z /dev/dvfel 2>/dev/null | grep -q 'object_r:firetv_fel_device:s0'; then
            chmod 000 "$node" && chown 0:0 "$node" && chcon u:object_r:firetv_fel_device:s0 "$node" &&
                chmod 222 "$node"
            exit
        fi
        sleep 1
    done
    echo "Players cannot report menus and subtitles: no player device policy"
) &
