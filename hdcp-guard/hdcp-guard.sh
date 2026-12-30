#!/system/bin/sh
# Loads the kernel module hdcp_guard and tells it when local video may be shown although
# HDCP failed. It trusts each report for 2.5 s and checks for protected video itself on
# every frame, so if this script stops, Fire OS's blanking returns.
# Runs until this Magisk module is disabled or removed and the kernel module is unloaded.
MODDIR=${0%/*}
umask 077
# Needs Magisk's ash. Fire OS mksh closes fd 9 before flock.
exec 9>/dev/firetv-av-hdcp.lock
lock() { /data/adb/magisk/busybox flock -n 9; }
# The second try is for a script that was just finishing when this one was started.
lock || { sleep 2; lock; } || exit 0
state=/dev/firetv-av-hdcp.state
params=/sys/module/hdcp_guard/parameters
binder=/sys/kernel/debug/binder/proc
hdmi=/sys/class/switch
# Present while a new load is on trial. Left over at startup: the Cube went down soon after loading.
trial=$MODDIR/hdcp-guard.trial
players='org.xbmc.kodi.fel com.github.damontecres.wholphin.fel'
resumed=' (org\.xbmc\.kodi\.fel|com\.github\.damontecres\.wholphin\.fel)/'
sound=
current=
healthy=0

report() {
    [ "$current" != "$1" ] || return 0
    current=$1
    echo "$current" > "$state"
    echo "$(date '+%F %T') $*"
}
wanted() {
    [ -e "$MODDIR/module.prop" ] && [ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ]
}
set_param() { echo "$2" > "$params/$1"; } 2>/dev/null
revoke() { [ ! -d "$params" ] || set_param seen 0; }
trap revoke EXIT
trap 'exit 0' HUP INT TERM

# HDMI is connected and HDCP is not up. Otherwise there is nothing to lift.
hdcp_failed() {
    [ "$(cat $hdmi/hdmi/state)" = 1 ] && [ "$(cat $hdmi/hdcp/state)" = 0 ]
}
# dumpsys succeeds even when its time limit cut the output short.
list() {
    dump=$(dumpsys -t 2 "$@" 2>/dev/null) || return 1
    case "$dump" in *'DUMP TIMEOUT'*) return 1 ;; esac
}
# Every resumed activity belongs to an allowed player and nothing is in picture-in-picture.
player_in_front() {
    list activity activities || return 1
    [ "$(printf '%s\n' "$dump" | grep -c 'mode=pinned')" = 0 ] || return 1
    front=$(printf '%s\n' "$dump" | grep 'mResumedActivity: ActivityRecord') || return 1
    [ "$(printf '%s\n' "$front" | grep -cvE "$resumed")" = 0 ]
}
# The module sees protected video in secure memory. It cannot see protected sound, or DRM that
# decrypts in software. So nothing is reported while a player holds any Android DRM object, or
# while another app that holds one is playing sound. Some apps hold one all the time.
no_other_drm() {
    nodes=$(cat "$binder/$(pidof mediadrmserver)" 2>/dev/null) && [ -n "$nodes" ] || return 1
    list audio || return 1
    case "$dump" in *'  players:'*) ;; *) return 1 ;; esac
    uids=" $(printf '%s\n' "$dump" |
        sed -n 's/^  ID:.* u\/pid:\([0-9]\{5,\}\)\/.* state:started .*/\1/p' | tr '\n' ' ') "
    for player in $players; do
        [ -e "/data/data/$player" ] || continue
        uid=$(stat -c %u "/data/data/$player") || return 1
        uids="$uids$uid "
    done
    for pid in $(printf '%s\n' "$nodes" | sed -n 's/^  node .* proc \([0-9 ]*\)$/\1/p'); do
        uid=$(stat -c %u "/proc/$pid" 2>/dev/null) || return 1
        case "$uids" in *" $uid "*) return 1 ;; esac
    done
}

start() {
    if [ ! -d "$params" ]; then
        if [ -e "$trial" ]; then report crashed; exit 0; fi
        . "$MODDIR/firmware.sh"
        supported_firmware || { report failed unsupported firmware; exit 0; }
        [ -d "$binder" ] || { report failed cannot see which apps use DRM; exit 0; }
        touch "$trial" && sync || { report failed cannot write "$trial"; exit 0; }
        healthy=0
        if ! insmod "$MODDIR/hdcp_guard.ko"; then
            rm -f "$trial"
            report failed the module did not load, see the kernel log
            exit 0
        fi
    fi
    set_param arm 1 || { report failed cannot arm; exit 0; }
    report active
}
# Android's HDMI sound output has to follow the module.
start_sound() {
    [ -z "$sound" ] || ! kill -0 "$sound" 2>/dev/null || return 0
    CLASSPATH="$MODDIR/hdmi-audio.dex" app_process / HdmiAudio $$ 9>&- &
    sound=$!
}
# Can take a while: disarming needs displayed frames, and a picture that was blanked through the
# display clip needs the module until the next unmute. New lifts are off from the first step.
stop() {
    if [ -d "$params" ]; then
        report stopping
        revoke
        set_param arm 0 || return 1
        grep -q ' closed=0 ' "$params/state" || return 1
        rmmod hdcp_guard || return 1
    fi
    rm -f "$trial"
    # Ends by itself once Android's setting is back in Fire OS's hands.
    [ -z "$sound" ] || ! kill -0 "$sound" 2>/dev/null
}

# If an earlier script was killed, its sound helper is replaced. The new one first corrects
# Android's setting, also when this Magisk module is off by now.
if pkill -f 'app_process / HdmiAudio' 2>/dev/null || [ -d "$params" ]; then start_sound; fi
while :; do
    if wanted; then
        [ "$current" = active ] && [ -d "$params" ] || start
        start_sound
        # Time first: a report is never dated later than it really was.
        read -r now rest < /proc/uptime
        if hdcp_failed && player_in_front && no_other_drm; then
            set_param seen "${now%.*}${now#*.}"
        else
            revoke
        fi
        healthy=$((healthy+1))
        [ "$healthy" != 60 ] || rm -f "$trial"
    elif stop && ! wanted; then
        report off
        exit 0
    fi
    sleep 1
done
