#!/system/bin/sh
[ "$3" = module-request ] || exit 0
MODDIR=${0%/scripts/*}
[ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 0
bridge=content://net.signde.firetvav.bridge
request=$(/system/bin/content call --user 0 --uri "$bridge" --method request) || exit 1
record=$(printf '%s\n' "$request" | sed -n 's/^Result: Bundle\[{value=\([a-f0-9-]\{36\}:[a-z0-9]*\)}\]$/\1/p')
[ -n "$record" ] || exit 0
id=${record%:*}
command=${record#*:}
case "$command" in status|mvc0|mvc1|ac40|ac41|remote0|remote1|overlay[01]|dnr[01]|nr[01]|sharp[01]|edge[01]|defaults) ;; *) exit 1 ;; esac
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/scripts/remote-prompt.sh"
. "$MODDIR/video/verify-device.sh"
. "$MODDIR/scripts/picture.sh"
pq_init
mvc_available=0
if verify_video_device && [ -f "$MODDIR/video/mvc3d/$FEL_PROFILE/mvc3d.ko" ]; then mvc_available=1; fi
result=ok
case "$command" in
    dnr?) pq_change DISABLE_DEBLOCKING "${command#dnr}" || result=failed ;;
    nr?) pq_change ENABLE_TEMPORAL_NR "${command#nr}" || result=failed ;;
    sharp?) pq_change ENABLE_SHARPENING "${command#sharp}" || result=failed ;;
    edge?) pq_change DISABLE_EDGE_SMOOTHING "${command#edge}" || result=failed ;;
    defaults)
        for key in $pq_options; do
            pq_change "$key" 0 || result=failed
        done ;;
    overlay?)
        next=${command#overlay}
        if sed -i "s/^ENABLE_AUDIO_OVERLAY=.*/ENABLE_AUDIO_OVERLAY=$next/" "$MODDIR/config.sh"; then
            if [ "$next" = 1 ]; then
                /data/adb/magisk/busybox sh "$MODDIR/scripts/audio-overlay.sh" </dev/null >/dev/null 2>&1 &
            fi
        else
            result=failed
        fi ;;
    ac4?) sed -i "s/^HIDE_AC4_DECODER=.*/HIDE_AC4_DECODER=${command#ac4}/" "$MODDIR/config.sh" || result=failed ;;
    remote?)
        next=${command#remote}
        if sed -i "s/^HIDE_REMOTE_PROMPT=.*/HIDE_REMOTE_PROMPT=$next/" "$MODDIR/config.sh"; then
            remote_apply "$next" || result=failed
        else
            result=failed
        fi ;;
    mvc?)
        next=${command#mvc}
        if [ "$ENABLE_MVC3D" != "$next" ]; then
            sh "$MODDIR/scripts/set-mvc.sh" "$MODDIR" "$next" > "$MODDIR/video/mvc3d-action.txt" 2>&1 || result=failed
        fi ;;
esac
. "$MODDIR/config.sh" || exit 1
mvc=idle
[ "$mvc_available" = 1 ] || mvc=unavailable
[ ! -d /sys/module/mvc3d ] || mvc=running
ac4=unknown
if [ -r /vendor/etc/media_codecs.xml ]; then
    if grep -q 'OMX\.amlogic\.audio\.decoder\.ac4' /vendor/etc/media_codecs.xml; then ac4=0; else ac4=1; fi
fi
remote=0
[ "$(getprop "$remote_property")" != false ] || remote=1
state="$result,$ENABLE_MVC3D,$mvc,$HIDE_AC4_DECODER,$ac4,$HIDE_REMOTE_PROMPT,$remote"
for key in $pq_options; do
    state="$state,$(pq_saved "$key"),$(pq_status "$key")"
done
overlay=off
if [ "$ENABLE_AUDIO_OVERLAY" = 1 ]; then
    overlay=$(cat /dev/firetv-av-ssm.state 2>/dev/null)
    [ "$command" != overlay1 ] || overlay=starting
    case "$overlay" in waiting|starting|active|failed) ;; *) overlay=unavailable ;; esac
fi
state="$state,$ENABLE_AUDIO_OVERLAY,$overlay"
/system/bin/content call --user 0 --uri "$bridge" --method result --arg "$id:$state" >/dev/null
