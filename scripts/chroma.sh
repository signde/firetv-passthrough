#!/system/bin/sh
# Share one write-only device with all players. Never change global dim_cfg.
MODDIR=$1
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/video/verify-device.sh"
verify_video_device || exit 1
case "$ENABLE_CHROMA_POSITION:$ENABLE_PROGRESSIVE_BYPASS" in
    1:1) options=3 ;;
    1:0) options=1 ;;
    0:1) options=2 ;;
    *) exit 0 ;;
esac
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
for attempt in $(seq 1 50); do
    [ ! -c /dev/ftav_chroma ] || break
    sleep 0.1
done
node=/dev/ftav_chroma
# Keep access closed until the FEL policy and root ownership are in place.
[ -c "$node" ] && chmod 000 "$node" &&
    chown 0:0 "$node" && chcon u:object_r:firetv_fel_device:s0 "$node" &&
    chmod 222 "$node"
