#!/system/bin/sh
# Optional Cube 3 monitor. Wait for Amazon's own process, never launch it.
MODDIR=${0%/scripts/*}
umask 077
[ "$(getprop ro.product.device)" = gazelle ] || exit 0
# Use Magisk ash at both call sites. Fire OS mksh closes fd 7 before flock.
exec 7>/dev/firetv-av-ssm.lock
/data/adb/magisk/busybox flock -n 7 || exit 0
state=/dev/firetv-av-ssm.state
log=/dev/firetv-av-ssm.log
child=
stop() {
    [ -n "$child" ] || return 0
    kill -INT "$child" 2>/dev/null
    wait "$child" 2>/dev/null
    child=
}
trap 'stop; rm -f "$state" "$log"' EXIT
trap 'exit 0' HUP INT TERM
enabled() {
    [ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || return 1
    while IFS= read -r line; do
        if [ "$line" = ENABLE_AUDIO_OVERLAY=1 ]; then return 0; fi
    done < "$MODDIR/config.sh"
    return 1
}
enabled || exit 0
# Only target the stock system app. Check the owner as well as the process name.
[ "$(pm path com.amazon.ssm)" = package:/system/priv-app/SystemStatusMonitor/SystemStatusMonitor.apk ] || exit 1
info=$(dumpsys package com.amazon.ssm | sed -n 's/^ *userId=\([0-9]*\).*/uid=\1/p;s/^ *versionName=/version=/p')
uid=$(echo "$info" | sed -n 's/^uid=//p')
[ -n "$uid" ] && echo "$info" | grep -qx 'version=5[.]01' || exit 1
# SSM 5.01 keeps its process alive even when the user hides the panel.
# Read its saved switch without starting an Android process or sourcing app data.
prefs=/data/user/0/com.amazon.ssm/shared_prefs/com.amazon.ssm_preferences.xml
advanced() {
    [ -f "$prefs" ] && [ ! -L "$prefs" ] || return 1
    while read -r line; do
        if [ "$line" = '<boolean name="enable_advanced_metrics" value="true" />' ]; then return 0; fi
    done < "$prefs"
    return 1
}
current=
report() {
    [ "$current" != "$1" ] || return 0
    current=$1
    echo "$current" > "$state"
}

last=
while enabled; do
    if ! advanced; then
        stop
        last=
        report waiting
    elif [ -n "$child" ]; then
        if ! kill -0 "$child" 2>/dev/null; then
            stop
            report failed
        elif [ "$current" = starting ]; then
            if grep -q FTAV_SSM_READY "$log"; then
                report active
            elif [ "$tries" -ge 10 ]; then
                stop
                report failed
            else
                tries=$((tries+1))
            fi
        fi
    else
        pid=$(pidof com.amazon.ssm)
        case "$pid" in
            ''|*[!0-9]*) last=; report waiting ;;
            *)
                # Try once per process until the user cycles Advanced Options.
                if [ "$pid" != "$last" ] && [ "$(stat -c %u /proc/"$pid")" = "$uid" ]; then
                    last=$pid
                    report starting
                    "$MODDIR/bin/frida-inject" -p "$pid" -s "$MODDIR/bin/ssm-audio.js" -R qjs \
                        </dev/null >"$log" 2>&1 7>&- &
                    child=$!
                    tries=1
                fi ;;
        esac
    fi
    if [ "$current" = starting ]; then sleep 1; else sleep 3; fi
done
