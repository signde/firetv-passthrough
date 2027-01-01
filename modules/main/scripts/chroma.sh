#!/system/bin/sh
# Share one write-only device with all players. Never change global dim_cfg.
MODDIR=$1
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/video/verify-device.sh"
verify_video_device || exit 1
options=0
[ "$ENABLE_CHROMA_POSITION" != 1 ] || options=1
[ "$ENABLE_PROGRESSIVE_BYPASS" != 1 ] || options=$((options + 2))
# 1080p is checked on PS7718 only.
[ "${ENABLE_PROGRESSIVE_BYPASS_1080P:-0}:$FEL_PROFILE" != 1:ps7718 ] || options=$((options + 8))
# So is the color noise filter.
[ "${ENABLE_COLOR_FILTER_BYPASS:-0}:$FEL_PROFILE" != 1:ps7718 ] || options=$((options + 16))
[ "$options" != 0 ] || exit 0
# Reuse the existing player device policy once the FEL loader has installed it.
# No additional live policy reload. No access if the policy is unavailable.
[ "$ENABLE_FEL" = 1 ] || exit 1
for attempt in $(seq 1 120); do
    [ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 1
    if [ -c /dev/dvfel ] && ls -Z /dev/dvfel | grep -q 'object_r:firetv_fel_device:s0'; then break; fi
    sleep 1
done
ls -Z /dev/dvfel | grep -q 'object_r:firetv_fel_device:s0' || exit 1
insmod "$MODDIR/video/chroma/$FEL_PROFILE/ftav_chroma.ko" options="$options" || exit 1
# The helper drops the color noise filter if it does not know this kernel's code for it. The other options still work.
[ $((options & 16)) = 0 ] || [ $(($(cat /sys/module/ftav_chroma/parameters/options) & 16)) != 0 ] ||
    touch "$MODDIR/video/chroma-filter.failed"
for attempt in $(seq 1 50); do
    [ ! -c /dev/ftav_chroma ] || break
    sleep 0.1
done
node=/dev/ftav_chroma
# Keep access closed until the FEL policy and root ownership are in place.
[ -c "$node" ] && chmod 000 "$node" &&
    chown 0:0 "$node" && chcon u:object_r:firetv_fel_device:s0 "$node" &&
    chmod 222 "$node"
