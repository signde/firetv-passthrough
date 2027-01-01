#!/system/bin/sh
MODDIR=${0%/scripts/*}
[ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || exit 0
case "$3" in
    update-request) exec /data/adb/magisk/busybox sh "$MODDIR/scripts/update.sh" ;;
    module-request) ;;
    *) exit 0 ;;
esac
bridge=content://net.signde.firetvav.bridge
request=$(/system/bin/content call --user 0 --uri "$bridge" --method request) || exit 1
record=$(printf '%s\n' "$request" | sed -n 's/^Result: Bundle\[{value=\([a-f0-9-]\{36\}:[a-z0-9]*\)}\]$/\1/p')
[ -n "$record" ] || exit 0
id=${record%:*}
command=${record#*:}
case "$command" in status|mvc0|mvc1|ac40|ac41|remote0|remote1|dnr[01]|nr[01]|sharp[01]|edge[01]|pcm[01]|mono[01]|handoff[01]|overlay[01]|chroma[01]|skipdi[01]|skiphd[01]|skipcnf[01]|hdrbits[01]|dvblack[01]|dvl[01]|dvbars[01]|dvmenu[01]|dvsubs[01]|dvcrop[01]|dvsix[01]|wvc[01]|usb[01]|usbvol[01]|hdmiin[01]|avbits[01]|hchroma[01]|dvdcolor[01]|defaults) ;; *) exit 1 ;; esac
. "$MODDIR/config.sh" || exit 1
. "$MODDIR/scripts/remote-prompt.sh"
. "$MODDIR/scripts/usb-direct.sh"
. "$MODDIR/video/verify-device.sh"
. "$MODDIR/scripts/picture.sh"
pq_init
mvc_available=0
if verify_video_device && [ -f "$MODDIR/video/mvc3d/$FEL_PROFILE/mvc3d.ko" ]; then mvc_available=1; fi
companion=${MODDIR%/*}/firetv_native_pcm
# A receipt exists only in the newly mounted module, never the old live one.
if [ "$command" = status ] && [ -s "$MODDIR/updated-from-app" ]; then
    receipt=$(cat "$MODDIR/updated-from-app")
    code=${receipt%:*}
    if grep -qx "versionCode=$code" "$MODDIR/module.prop" &&
       cmp -s "$MODDIR/bin/FireTVAV.apk" /system/app/FireTVAV/FireTVAV.apk &&
       { [ "$receipt" = "$code:single" ] ||
         { grep -qx "versionCode=$code" "$companion/module.prop" &&
           (cd "$companion" && sha256sum -c payload.sha256 >/dev/null 2>&1); }; }; then
        /system/bin/content call --user 0 --uri "$bridge" --method installed --arg "$receipt" |
            grep -q 'value=ok' && rm -f "$MODDIR/updated-from-app"
    fi
fi
result=ok
hdr10_live=/sys/module/ftav_hdr10/parameters/enabled
hchroma_live=/sys/module/ftav_hchroma/parameters/enabled
dvdcolor_live=/sys/module/ftav_dvdcolor/parameters/enabled
dvblack_live=/sys/module/ftav_dvblack/parameters/enabled
av1_live=/sys/module/ftav_av1/parameters/enabled
# The Dolby Vision levels helper takes its options while it runs.
dv_live=/sys/module/ftav_dvlevels/parameters
dv_set() {
    sed -i "s/^$1=.*/$1=$3/" "$MODDIR/config.sh" || return 1
    [ ! -d "$dv_live" ] || echo "$3" > "$dv_live/$2"
}
case "$command" in
    dnr?) pq_change DISABLE_DEBLOCKING "${command#dnr}" || result=failed ;;
    nr?) pq_change ENABLE_TEMPORAL_NR "${command#nr}" || result=failed ;;
    sharp?) pq_change ENABLE_SHARPENING "${command#sharp}" || result=failed ;;
    edge?) pq_change DISABLE_EDGE_SMOOTHING "${command#edge}" || result=failed ;;
    chroma?) sed -i "s/^ENABLE_CHROMA_POSITION=.*/ENABLE_CHROMA_POSITION=${command#chroma}/" "$MODDIR/config.sh" || result=failed ;;
    skipdi?) sed -i "s/^ENABLE_PROGRESSIVE_BYPASS=.*/ENABLE_PROGRESSIVE_BYPASS=${command#skipdi}/" "$MODDIR/config.sh" || result=failed ;;
    skiphd?) sed -i "s/^ENABLE_PROGRESSIVE_BYPASS_1080P=.*/ENABLE_PROGRESSIVE_BYPASS_1080P=${command#skiphd}/" "$MODDIR/config.sh" || result=failed ;;
    skipcnf?) sed -i "s/^ENABLE_COLOR_FILTER_BYPASS=.*/ENABLE_COLOR_FILTER_BYPASS=${command#skipcnf}/" "$MODDIR/config.sh" || result=failed ;;
    hchroma?)
        # The helper starts and stops without a reboot. The next video follows it.
        value=${command#hchroma}
        if ! sed -i "s/^ENABLE_HORIZONTAL_CHROMA=.*/ENABLE_HORIZONTAL_CHROMA=$value/" "$MODDIR/config.sh"; then
            result=failed
        elif [ -f "$hchroma_live" ]; then
            echo "$value" > "$hchroma_live" || result=failed
        elif [ "$value" = 1 ]; then
            rm -f "$MODDIR/video/hchroma.failed"
            if ! sh "$MODDIR/scripts/hchroma.sh" "$MODDIR" > "$MODDIR/video/hchroma.log" 2>&1; then
                touch "$MODDIR/video/hchroma.failed"
                result=failed
            fi
        fi ;;
    dvdcolor?)
        # The helper starts and stops at once, without a reboot.
        value=${command#dvdcolor}
        if ! sed -i "s/^ENABLE_DVD_COLOR=.*/ENABLE_DVD_COLOR=$value/" "$MODDIR/config.sh"; then
            result=failed
        elif [ -f "$dvdcolor_live" ]; then
            echo "$value" > "$dvdcolor_live" || result=failed
        elif [ "$value" = 1 ]; then
            rm -f "$MODDIR/video/dvdcolor.failed"
            if ! sh "$MODDIR/scripts/dvdcolor.sh" "$MODDIR" > "$MODDIR/video/dvdcolor.log" 2>&1; then
                touch "$MODDIR/video/dvdcolor.failed"
                result=failed
            fi
        fi ;;
    hdrbits?)
        # The helper starts and stops at once, without a reboot.
        value=${command#hdrbits}
        if ! sed -i "s/^ENABLE_FULL_HDR10_DEPTH=.*/ENABLE_FULL_HDR10_DEPTH=$value/" "$MODDIR/config.sh"; then
            result=failed
        elif [ -f "$hdr10_live" ]; then
            echo "$value" > "$hdr10_live" || result=failed
        elif [ "$value" = 1 ]; then
            rm -f "$MODDIR/video/hdr10.failed"
            if ! sh "$MODDIR/scripts/hdr10.sh" "$MODDIR" > "$MODDIR/video/hdr10.log" 2>&1; then
                touch "$MODDIR/video/hdr10.failed"
                result=failed
            fi
        fi ;;
    avbits?)
        # The helper starts and stops without a reboot. The next video follows it.
        value=${command#avbits}
        if ! sed -i "s/^ENABLE_FULL_AV1_DEPTH=.*/ENABLE_FULL_AV1_DEPTH=$value/" "$MODDIR/config.sh"; then
            result=failed
        elif [ -f "$av1_live" ]; then
            echo "$value" > "$av1_live" || result=failed
        elif [ "$value" = 1 ]; then
            rm -f "$MODDIR/video/av1.failed"
            if ! sh "$MODDIR/scripts/av1.sh" "$MODDIR" > "$MODDIR/video/av1.log" 2>&1; then
                touch "$MODDIR/video/av1.failed"
                result=failed
            fi
        fi ;;
    dvblack?)
        # The helper starts and stops at once, without a reboot.
        value=${command#dvblack}
        if ! sed -i "s/^ENABLE_DV_BLACK_LEVEL=.*/ENABLE_DV_BLACK_LEVEL=$value/" "$MODDIR/config.sh"; then
            result=failed
        elif [ -f "$dvblack_live" ]; then
            echo "$value" > "$dvblack_live" || result=failed
        elif [ "$value" = 1 ]; then
            rm -f "$MODDIR/video/dvblack.failed"
            if ! sh "$MODDIR/scripts/dvblack.sh" "$MODDIR" > "$MODDIR/video/dvblack.log" 2>&1; then
                touch "$MODDIR/video/dvblack.failed"
                result=failed
            fi
        fi ;;
    dvl?)
        dv_set ENABLE_DV_FILM_LEVELS enabled "${command#dvl}" || result=failed
        if [ "$command" = dvl1 ] && [ ! -d "$dv_live" ]; then
            rm -f "$MODDIR/video/dv-levels.failed"
            if ! sh "$MODDIR/scripts/dv-levels.sh" "$MODDIR" > "$MODDIR/video/dv-levels.log" 2>&1; then
                touch "$MODDIR/video/dv-levels.failed"
                result=failed
            fi
        fi ;;
    dvbars?) dv_set ENABLE_DV_LEVEL5 level5 "${command#dvbars}" || result=failed ;;
    dvmenu?) dv_set ENABLE_DV_LEVEL5_MENU_ZERO level5_osd "${command#dvmenu}" || result=failed ;;
    dvsubs?) dv_set ENABLE_DV_LEVEL5_SUBTITLE_ZERO level5_subt "${command#dvsubs}" || result=failed ;;
    dvcrop?) dv_set ENABLE_DV_LEVEL5_CROPPED level5_cropped "${command#dvcrop}" || result=failed ;;
    dvsix?) dv_set ENABLE_DV_LEVEL6 level6 "${command#dvsix}" || result=failed ;;
    defaults)
        sed -i -e 's/^ENABLE_CHROMA_POSITION=.*/ENABLE_CHROMA_POSITION=0/' -e 's/^ENABLE_PROGRESSIVE_BYPASS=.*/ENABLE_PROGRESSIVE_BYPASS=0/' \
            -e 's/^ENABLE_PROGRESSIVE_BYPASS_1080P=.*/ENABLE_PROGRESSIVE_BYPASS_1080P=0/' \
            -e 's/^ENABLE_HORIZONTAL_CHROMA=.*/ENABLE_HORIZONTAL_CHROMA=0/' \
            -e 's/^ENABLE_COLOR_FILTER_BYPASS=.*/ENABLE_COLOR_FILTER_BYPASS=0/' \
            -e 's/^ENABLE_DVD_COLOR=.*/ENABLE_DVD_COLOR=0/' "$MODDIR/config.sh" || result=failed
        [ ! -f "$hchroma_live" ] || echo 0 > "$hchroma_live" || result=failed
        [ ! -f "$dvdcolor_live" ] || echo 0 > "$dvdcolor_live" || result=failed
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
    # Choosing again also clears an earlier failure.
    wvc?) sed -i "s/^ENABLE_VC1_DECODER=.*/ENABLE_VC1_DECODER=${command#wvc}/" "$MODDIR/config.sh" &&
        rm -f "$MODDIR/vc1/failed" || result=failed ;;
    ac4?) sed -i "s/^HIDE_AC4_DECODER=.*/HIDE_AC4_DECODER=${command#ac4}/" "$MODDIR/config.sh" || result=failed ;;
    pcm?)
        # Direct USB output goes on and off with it.
        if [ "${ENABLE_USB_DIRECT:-0}" = 1 ]; then
            usb_direct_set "$MODDIR" ENABLE_NATIVE_RATE_PCM "${command#pcm}" || result=failed
        else
            sed -i "s/^ENABLE_NATIVE_RATE_PCM=.*/ENABLE_NATIVE_RATE_PCM=${command#pcm}/" "$MODDIR/config.sh" || result=failed
        fi ;;
    usb?) usb_direct_set "$MODDIR" ENABLE_USB_DIRECT "${command#usb}" || result=failed ;;
    usbvol?) usb_direct_set "$MODDIR" USB_VOLUME_CONTROL "${command#usbvol}" || result=failed ;;
    # Choosing again also clears an earlier failure.
    hdmiin?) sed -i "s/^ENABLE_HDMI_INPUT_48K=.*/ENABLE_HDMI_INPUT_48K=${command#hdmiin}/" "$MODDIR/config.sh" &&
        rm -f "$MODDIR/hdmi-input-rate.failed" || result=failed ;;
    mono?)
        # The mono setting belongs to the Zygisk companion module.
        if [ -f "$companion/config.sh" ]; then
            sed -i "s/^MONO_MOVIE_CENTER=.*/MONO_MOVIE_CENTER=${command#mono}/" "$companion/config.sh" || result=failed
        else
            result=failed
        fi ;;
    handoff?)
        # So does whether a paused app gives up the hi-res output. Companions before that setting have no line for it.
        if grep -q '^HIRES_HANDOFF=' "$companion/config.sh" 2>/dev/null; then
            sed -i "s/^HIRES_HANDOFF=.*/HIRES_HANDOFF=${command#handoff}/" "$companion/config.sh" || result=failed
        else
            result=failed
        fi ;;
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
# Native-rate PCM, Cube 3 only: 1 while Fire OS's hi-res path is on. The audio runtime turns it on once it is ready
# with the hi-res port guard: starting until then, noguard if the guard could not be installed.
pcm=unavailable
if [ "$(getprop ro.product.device)" = gazelle ]; then
    if [ "$(getprop highresaudio.enable)" = 1 ]; then pcm=1
    elif [ "${ENABLE_NATIVE_RATE_PCM:-0}" != 1 ]; then pcm=0
    elif [ ! -f /dev/firetv_dtshd/ready ]; then pcm=starting
    elif [ ! -f /dev/firetv_dtshd/hires-guard ]; then pcm=noguard
    else pcm=0
    fi
fi
# The Zygisk companion, which keeps the mono and hi-res output settings: none, pending (installed, reboot to finish),
# nozygisk (Magisk skips it), off or enabled. The boot marker cannot confirm which players are converting audio.
# For the hi-res output setting also outdated: a companion from before it.
native=unavailable
mono=0
handoff=0
outdated=0
if [ "$pcm" != unavailable ]; then
    native=none
    if [ -f "$companion/module.prop" ] && [ -s "$companion/zygisk/armeabi-v7a.so" ] &&
       [ -f "$companion/config.sh" ] && [ ! -e "$companion/disable" ] && [ ! -e "$companion/remove" ]; then
        mono=$(sed -n 's/^MONO_MOVIE_CENTER=\([01]\)$/\1/p' "$companion/config.sh" 2>/dev/null)
        handoff=$(sed -n 's/^HIRES_HANDOFF=\([01]\)$/\1/p' "$companion/config.sh" 2>/dev/null)
        grep -q '^HIRES_HANDOFF=' "$companion/config.sh" || outdated=1
        if [ "$(/data/adb/magisk/magisk --sqlite "SELECT value FROM settings WHERE key='zygisk'")" != value=1 ]; then
            native=nozygisk
        elif [ -f "$companion/active" ]; then
            native=enabled
        else
            native=off
        fi
    elif [ -f "${MODDIR%/*}_update/firetv_native_pcm/module.prop" ]; then
        native=pending
    fi
fi
state="$result,$ENABLE_MVC3D,$mvc,$HIDE_AC4_DECODER,$ac4,$HIDE_REMOTE_PROMPT,$remote"
for key in $pq_options; do
    state="$state,$(pq_saved "$key"),$(pq_status "$key")"
done
state="$state,${ENABLE_NATIVE_RATE_PCM:-0},$pcm,${mono:-0},$native"
[ "$outdated" = 0 ] || native=outdated
state="$state,${handoff:-0},$native"
overlay=off
if [ "$ENABLE_AUDIO_OVERLAY" = 1 ]; then
    overlay=$(cat /dev/firetv-av-ssm.state 2>/dev/null)
    [ "$command" != overlay1 ] || overlay=starting
    case "$overlay" in waiting|starting|active|failed) ;; *) overlay=unavailable ;; esac
fi
state="$state,$ENABLE_AUDIO_OVERLAY,$overlay"
chroma=unavailable
bypass=unavailable
bypass_hd=unavailable
bypass_filter=unavailable
if [ "$pq_supported" = 1 ] && [ "$ENABLE_FEL" = 1 ] && [ -f "$MODDIR/video/chroma/$FEL_PROFILE/ftav_chroma.ko" ]; then
    chroma=0
    bypass=0
    [ "$FEL_PROFILE" != ps7718 ] || { bypass_hd=0; bypass_filter=0; }
    if [ -c /dev/ftav_chroma ] && [ "$(stat -c %a /dev/ftav_chroma)" = 222 ]; then
        options=$(cat /sys/module/ftav_chroma/parameters/options)
        [ $((${options:-0} & 1)) = 0 ] || chroma=1
        [ $((${options:-0} & 2)) = 0 ] || bypass=1
        [ $((${options:-0} & 8)) = 0 ] || bypass_hd=1
        [ $((${options:-0} & 16)) = 0 ] || bypass_filter=1
        [ "$bypass_filter" = unavailable ] || [ ! -f "$MODDIR/video/chroma-filter.failed" ] || bypass_filter=failed
    elif [ -f "$MODDIR/video/chroma.failed" ]; then
        chroma=failed
        bypass=failed
        [ "$bypass_hd" = unavailable ] || { bypass_hd=failed; bypass_filter=failed; }
    fi
fi
state="$state,$ENABLE_CHROMA_POSITION,$chroma,$ENABLE_PROGRESSIVE_BYPASS,$bypass"
hdr10=unavailable
if verify_video_device && [ -f "$MODDIR/video/hdr10/$FEL_PROFILE/ftav_hdr10.ko" ]; then
    hdr10=0
    if [ -f "$hdr10_live" ]; then
        case "$(cat "$hdr10_live")" in Y|1) hdr10=1 ;; esac
    elif [ -f "$MODDIR/video/hdr10.failed" ]; then
        hdr10=failed
    fi
fi
state="$state,${ENABLE_FULL_HDR10_DEPTH:-0},$hdr10"
dvblack=unavailable
if verify_video_device && [ -f "$MODDIR/video/dvblack/$FEL_PROFILE/ftav_dvblack.ko" ]; then
    dvblack=0
    if [ -f "$dvblack_live" ]; then
        case "$(cat "$dvblack_live")" in Y|1) dvblack=1 ;; esac
    elif [ -f "$MODDIR/video/dvblack.failed" ]; then
        dvblack=failed
    fi
fi
state="$state,${ENABLE_DV_BLACK_LEVEL:-0},$dvblack"
# Dolby Vision levels: 1 while the helper is at work. Its options follow the saved choice.
levels=unavailable
if verify_video_device && [ -f "$MODDIR/video/dvlevels/$FEL_PROFILE/ftav_dvlevels.ko" ]; then
    levels=0
    if [ -d "$dv_live" ]; then
        [ "$(cat "$dv_live/enabled")" != Y ] || levels=1
    elif [ -f "$MODDIR/video/dv-levels.failed" ]; then
        levels=failed
    fi
fi
option=$levels
[ "$levels" = unavailable ] || option=saved
state="$state,${ENABLE_DV_FILM_LEVELS:-0},$levels,${ENABLE_DV_LEVEL5:-1},$option"
state="$state,${ENABLE_DV_LEVEL5_MENU_ZERO:-1},$option,${ENABLE_DV_LEVEL5_SUBTITLE_ZERO:-1},$option"
state="$state,${ENABLE_DV_LEVEL5_CROPPED:-1},$option,${ENABLE_DV_LEVEL6:-0},$option"
# VC-1: 1 while the decoder is in Android's codec list, since the last start.
vc1=unavailable
if [ "$(getprop ro.product.device)" = gazelle ]; then vc1=$(sh "$MODDIR/scripts/vc1.sh" "$MODDIR" status); fi
state="$state,${ENABLE_VC1_DECODER:-0},$vc1"
# Direct USB output and its volume control, as they are since the last boot. nocompanion: on, but without a companion that
# opens apps' tracks for it, so almost everything still goes through Android's mixer.
usb=$(usb_direct_status "$MODDIR" /dev/firetv_dtshd)
direct=${usb%,*}
if [ "$direct" = 1 ] && { [ ! -f "$companion/usb-direct" ] || { [ "$native" != enabled ] && [ "$native" != outdated ]; }; }; then
    direct=nocompanion
fi
state="$state,${ENABLE_USB_DIRECT:-0},$direct,${USB_VOLUME_CONTROL:-1},${usb#*,}"
# The HDMI input: 1 while it runs at 48 kHz, since the last start.
input=unavailable
if [ "$(getprop ro.product.device)" = gazelle ]; then input=$(sh "$MODDIR/scripts/hdmi-input-rate.sh" "$MODDIR" status); fi
state="$state,${ENABLE_HDMI_INPUT_48K:-0},$input"
state="$state,${ENABLE_PROGRESSIVE_BYPASS_1080P:-0},$bypass_hd"
av1=unavailable
if verify_video_device && [ -f "$MODDIR/video/av1/$FEL_PROFILE/ftav_av1.ko" ]; then
    av1=0
    if [ -f "$av1_live" ]; then
        case "$(cat "$av1_live")" in Y|1) av1=1 ;; esac
    elif [ -f "$MODDIR/video/av1.failed" ]; then
        av1=failed
    fi
fi
state="$state,${ENABLE_FULL_AV1_DEPTH:-0},$av1"
hchroma=unavailable
if verify_video_device && [ -f "$MODDIR/video/hchroma/$FEL_PROFILE/ftav_hchroma.ko" ]; then
    hchroma=0
    if [ -f "$hchroma_live" ]; then
        case "$(cat "$hchroma_live")" in Y|1) hchroma=1 ;; esac
    elif [ -f "$MODDIR/video/hchroma.failed" ]; then
        hchroma=failed
    fi
fi
state="$state,${ENABLE_HORIZONTAL_CHROMA:-0},$hchroma"
state="$state,${ENABLE_COLOR_FILTER_BYPASS:-0},$bypass_filter"
dvdcolor=unavailable
if verify_video_device && [ -f "$MODDIR/video/dvdcolor/$FEL_PROFILE/ftav_dvdcolor.ko" ]; then
    dvdcolor=0
    if [ -f "$dvdcolor_live" ]; then
        case "$(cat "$dvdcolor_live")" in Y|1) dvdcolor=1 ;; esac
    elif [ -f "$MODDIR/video/dvdcolor.failed" ]; then
        dvdcolor=failed
    fi
fi
state="$state,${ENABLE_DVD_COLOR:-0},$dvdcolor"
# Report the Magisk install choice separately from the positional settings.
# Zygisk and PCM may be off even when the companion module is enabled.
update_mode=single
if [ -d "$companion" ] && [ ! -f "$companion/disable" ]; then
    update_mode=pair
fi
/system/bin/content call --user 0 --uri "$bridge" --method result --arg "$id:$state" \
    --extra "updateMode:s:$update_mode" >/dev/null
