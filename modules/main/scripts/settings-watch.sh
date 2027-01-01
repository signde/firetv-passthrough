#!/system/bin/sh
MODDIR=$1
pkg=net.signde.firetvav
dir=/data/user/0/$pkg
# The APK is mounted by Magisk. A different app cannot claim this channel.
while [ "$(getprop sys.boot_completed)" != 1 ]; do sleep 2; done
(
    . "$MODDIR/config.sh" || exit 1
    . "$MODDIR/video/verify-device.sh"
    . "$MODDIR/scripts/picture.sh"
    pq_init
    pq_boot
    rm -f "$MODDIR/video/chroma.failed" "$MODDIR/video/chroma-filter.failed"
    if [ "$ENABLE_CHROMA_POSITION" = 1 ] || [ "$ENABLE_PROGRESSIVE_BYPASS" = 1 ] ||
       [ "${ENABLE_PROGRESSIVE_BYPASS_1080P:-0}" = 1 ] || [ "${ENABLE_COLOR_FILTER_BYPASS:-0}" = 1 ]; then
        (
            sh "$MODDIR/scripts/chroma.sh" "$MODDIR" || touch "$MODDIR/video/chroma.failed"
        ) > "$MODDIR/video/chroma.log" 2>&1 &
    fi
    rm -f "$MODDIR/video/hchroma.failed"
    if [ "$ENABLE_HORIZONTAL_CHROMA" = 1 ]; then
        sh "$MODDIR/scripts/hchroma.sh" "$MODDIR" > "$MODDIR/video/hchroma.log" 2>&1 || touch "$MODDIR/video/hchroma.failed"
    fi
    rm -f "$MODDIR/video/dvdcolor.failed"
    if [ "$ENABLE_DVD_COLOR" = 1 ]; then
        sh "$MODDIR/scripts/dvdcolor.sh" "$MODDIR" > "$MODDIR/video/dvdcolor.log" 2>&1 || touch "$MODDIR/video/dvdcolor.failed"
    fi
    rm -f "$MODDIR/video/hdr10.failed"
    if [ "$ENABLE_FULL_HDR10_DEPTH" = 1 ]; then
        sh "$MODDIR/scripts/hdr10.sh" "$MODDIR" > "$MODDIR/video/hdr10.log" 2>&1 || touch "$MODDIR/video/hdr10.failed"
    fi
    rm -f "$MODDIR/video/dvblack.failed"
    if [ "$ENABLE_DV_BLACK_LEVEL" = 1 ]; then
        sh "$MODDIR/scripts/dvblack.sh" "$MODDIR" > "$MODDIR/video/dvblack.log" 2>&1 || touch "$MODDIR/video/dvblack.failed"
    fi
    rm -f "$MODDIR/video/av1.failed"
    if [ "$ENABLE_FULL_AV1_DEPTH" = 1 ]; then
        sh "$MODDIR/scripts/av1.sh" "$MODDIR" > "$MODDIR/video/av1.log" 2>&1 || touch "$MODDIR/video/av1.failed"
    fi
    rm -f "$MODDIR/video/dv-levels.failed"
    if [ "$ENABLE_DV_FILM_LEVELS" = 1 ]; then
        sh "$MODDIR/scripts/dv-levels.sh" "$MODDIR" > "$MODDIR/video/dv-levels.log" 2>&1 ||
            touch "$MODDIR/video/dv-levels.failed"
    fi
)
[ "$(pm path "$pkg")" = "package:/system/app/FireTVAV/FireTVAV.apk" ] || exit 1
if grep -qx 'ENABLE_AUDIO_OVERLAY=1' "$MODDIR/config.sh"; then
    /data/adb/magisk/busybox sh "$MODDIR/scripts/audio-overlay.sh" </dev/null >/dev/null 2>&1 &
fi
# Reattach if Android replaces the app data directory (for example, Clear data).
while :; do
    while [ ! -d "$dir" ]; do sleep 2; done
    /data/adb/magisk/busybox inotifyd "$MODDIR/scripts/settings-event.sh" "$dir:w" &
    watcher=$!
    trap 'kill "$watcher" 2>/dev/null; exit 0' TERM INT HUP
    wait "$watcher"
    sleep 2
done
