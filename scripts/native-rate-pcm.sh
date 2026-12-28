#!/system/bin/sh
# Native-rate PCM (Cube 3, ENABLE_NATIVE_RATE_PCM=1): Fire OS's hi-res PCM path, switched by the
# property highresaudio.enable, which apps' audio client reads when a track opens. The audio runtime
# (scripts/dts-service.sh) turns it on only once it is ready with the hi-res port guard in the audio HAL
# (src/gazelle-hires-ports.js), and off when that runtime ends, so no track opens on the path without the guard.
# The property is set in memory only. The module records the value it found first, puts that back when the
# runtime ends, or deletes the property if it had none, and keeps the record until that worked.
# With direct USB output on (scripts/usb-direct.sh), tracks for a USB DAC take the path too, and hang the audio service
# without the guard for that. The path then stays off unless both guards are in.
NATIVE_PCM_PROP=highresaudio.enable

# $1: the module folder.
native_pcm_wanted() {
    [ "$(getprop ro.product.device)" = gazelle ] && grep -qx 'ENABLE_NATIVE_RATE_PCM=1' "$1/config.sh" 2>/dev/null
}

native_pcm_present() {
    getprop | grep -qF "[$NATIVE_PCM_PROP]:"
}

# $1: the runtime's state folder. native-pcm there records what the property was before this module set it,
# "set:<value>" or "unset", and is written before the property changes.
native_pcm_on() {
    if [ ! -f "$1/native-pcm" ]; then
        [ "$(getprop "$NATIVE_PCM_PROP")" != 1 ] || return 0
        if native_pcm_present; then
            printf 'set:%s\n' "$(getprop "$NATIVE_PCM_PROP")"
        else
            echo unset
        fi > "$1/native-pcm.new" && mv -f "$1/native-pcm.new" "$1/native-pcm" || return 1
    fi
    resetprop -n "$NATIVE_PCM_PROP" 1 && [ "$(getprop "$NATIVE_PCM_PROP")" = 1 ] && return 0
    native_pcm_off "$1"
    return 1
}

# Puts back what native-pcm recorded, checked by reading the property back. Fails and keeps the record otherwise.
native_pcm_off() {
    [ -f "$1/native-pcm" ] || return 0
    saved=$(cat "$1/native-pcm")
    case "$saved" in
        set:*)
            resetprop -n "$NATIVE_PCM_PROP" "${saved#set:}"
            native_pcm_present && [ "$(getprop "$NATIVE_PCM_PROP")" = "${saved#set:}" ] || return 1
            ;;
        *)
            resetprop -d "$NATIVE_PCM_PROP"
            if native_pcm_present; then return 1; fi
            ;;
    esac
    rm -f "$1/native-pcm"
}

# When the runtime ends, and before it attaches again. $1: the state folder. Prints what to log; fails if the
# property could not be put back.
native_pcm_stop() {
    [ -f "$1/native-pcm" ] || return 0
    if native_pcm_off "$1"; then
        echo "Native-rate PCM off until the runtime is ready again."
    else
        echo "Native-rate PCM: could not put $NATIVE_PCM_PROP back (now '$(getprop "$NATIVE_PCM_PROP")'); kept its record to try again."
        return 1
    fi
}

# Each line of the runtime's events. $1: the module folder, $2: the state folder, $3: the line. Prints what to log.
native_pcm_event() {
    case "$3" in
        *'"kind":"hires-port-guard-installed"'*) touch "$2/hires-guard" ;;
        *'"kind":"usb-direct-guard-installed"'*) touch "$2/usb-guard" ;;
        *'"kind":"ready"'*)
            native_pcm_wanted "$1" || return 0
            if [ ! -f "$2/hires-guard" ]; then
                echo "Native-rate PCM stays off: the hi-res port guard is not in the audio HAL."
            elif [ ! -f "$2/usb-guard" ] && grep -qs 'name="usb_device direct"' /vendor/etc/usb_audio_policy_configuration.xml; then
                echo "Native-rate PCM stays off: the guard for direct USB output is not in the audio HAL."
            elif native_pcm_on "$2"; then
                echo "Native-rate PCM on: new tracks can take Fire OS's hi-res path."
            else
                echo "Native-rate PCM: could not set highresaudio.enable."
            fi
            ;;
    esac
}
