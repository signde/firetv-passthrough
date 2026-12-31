#!/system/bin/sh

# Only bounded checks after boot, resume or a service restart. Nothing queries the HAL
# while the event reader is idle, and neither the reader nor sleeps hold a wake lock.
wait_enabled() {
    remaining=$1
    while [ "$remaining" -gt 0 ]; do
        enabled || return 1
        if [ "$remaining" -gt 5 ]; then chunk=5; else chunk=$remaining; fi
        sleep "$chunk"
        remaining=$((remaining - chunk))
    done
    enabled
}

# The capture devices of sound card 0 that the Cube 3's HAL reads the HDMI input from. The kernel shows whether they are
# open, so this doesn't ask the HAL. One of them is enough: the HAL reopens them one by one when the sound changes format.
INPUT_DEVICES="1 2"
input_open() {
    for device in $INPUT_DEVICES; do
        read -r device_state 2>/dev/null < "/proc/asound/card0/pcm${device}c/sub0/status" || continue
        case "$device_state" in state:*) return 0 ;; esac
    done
    return 1
}

# While the HDMI input plays through a USB DAC, the Cube 3's HAL keeps the mode it has and answers with that. It has
# written a new one to this property by then, but doesn't change to it when the input closes: after_input sets it then.
# The property outlives both the input and the HAL, so it only counts while the input is open.
# $1: the answer after a set that succeeded. (aparam now and then aborts on its way out, so callers try more than once.)
bypass_held() {
    [ -n "$1" ] && [ "$1" != 6 ] && [ "$(getprop ro.product.device)" = gazelle ] &&
        [ "$(getprop vendor.media.audio.hal.hdmi.format)" = 6 ] && input_open
}

reconcile() {
    reason=$1
    case "$reason" in
        FrameworkRestart|AudioRestart)
            delays="0 5 15 40"
            log "$reason: checking BYPASS now, then at +5s, +20s and +60s."
            ;;
        HdmiInput)
            delays="0 5 15"
            log "$reason: checking BYPASS now; at +5s and +20s only if it doesn't take."
            ;;
        *)
            delays="0 5 15"
            log "$reason: checking BYPASS now, then at +5s and +20s."
            ;;
    esac
    mode=
    accepted=
    HELD=
    # No infinite retries if the HAL is unavailable or rejects the setting.
    for delay in $delays; do
        wait_enabled "$delay" || return 1
        mode=$(read_mode)
        if [ -z "$mode" ]; then
            log "$reason: audio service unavailable."
            continue
        fi
        if [ "$mode" != 6 ]; then
            log "$reason: applying BYPASS; observed hdmi_format=$mode"
            timeout 5 /system/bin/aparam set 0 hdmi_format=6 >> "$MODDIR/dolby.log" 2>&1
            result=$?
            [ "$result" != 0 ] || accepted=1
            mode=$(read_mode)
            log "$reason: set exit=$result; readback hdmi_format='$mode'"
            # More tries can't change it while the input is open.
            [ -z "$accepted" ] || ! bypass_held "$mode" || { HELD=1; break; }
        fi
        [ "$reason" != HdmiInput ] || [ "$mode" != 6 ] || break
    done
    if [ "$mode" = 6 ]; then
        log "$reason checks complete: hdmi_format=6. Waiting for an event."
    elif [ -n "$HELD" ]; then
        log "$reason checks complete: the HDMI input is open, BYPASS follows when it closes. Waiting for an event."
    else
        log "$reason checks failed: mode='$mode'. Will retry on the next event."
    fi
}

# Sets BYPASS once the HDMI input closes. Linux reports when its capture devices are closed, so nothing asks the HAL
# until then. If that fails, the next wake checks again.
# $1: a name for the pipe.
after_input() {
    INPUT_EVENTS=$1
    INPUT_WATCH=
    UNWATCHED='The HDMI input cannot be watched. BYPASS is checked again on the next event.'
    trap '[ -z "$INPUT_WATCH" ] || kill "$INPUT_WATCH" 2>/dev/null; rm -f "$INPUT_EVENTS"' EXIT
    trap 'exit 0' HUP INT TERM
    set --
    for device in $INPUT_DEVICES; do
        [ ! -e "/dev/snd/pcmC0D${device}c" ] || set -- "$@" "/dev/snd/pcmC0D${device}c:w0"
    done
    [ "$#" -gt 0 ] && rm -f "$INPUT_EVENTS" && mkfifo "$INPUT_EVENTS" || { log "$UNWATCHED"; exit 1; }
    inotifyd - "$@" > "$INPUT_EVENTS" 2>/dev/null &
    INPUT_WATCH=$!
    {
        # Looks once the watch is on, as the input can have closed before, and after each close. Linux reports a close
        # just before the device is free, hence the waits. If the input stays open, the HAL only changed the format.
        while :; do
            for delay in 1 5; do
                wait_enabled "$delay" || exit 0
                input_open || break
            done
            if ! input_open; then
                reconcile HdmiInput && [ -n "$HELD" ] || exit 0
            fi
            IFS= read -r event || { log "$UNWATCHED"; exit 1; }
        done
    } < "$INPUT_EVENTS"
    exit 0
}

# logcat brief format retains tags, so unrelated numeric events cannot look
# like screen-on. Native audio service restarts are reported by AudioService;
# a framework restart is also covered if the old AudioService died with it.
event_reason() {
    case "$1" in
        I/power_screen_state\(*\):\ \[1,*) echo Resume ;;
        I/boot_progress_enable_screen\(*\):\ *) echo FrameworkRestart ;;
        E/AudioService\(*\):\ Audioserver\ started.) echo AudioRestart ;;
        *) return 1 ;;
    esac
}
