#!/system/bin/sh
# Native-rate PCM over HDMI (Cube 3, ENABLE_NATIVE_RATE_PCM=1): Fire OS's hi-res PCM path, switched by the
# property highresaudio.enable, which apps' audio client reads when a track opens. The audio runtime
# (scripts/dts-service.sh) turns it on only once it is ready with the hi-res port guard in the audio HAL
# (src/gazelle-hires-ports.js), and off when that runtime ends, so no track opens on the path without the guard.
# The property is set in memory only, and removed only if this module set it.

# $1: the module folder.
native_pcm_wanted() {
    [ "$(getprop ro.product.device)" = gazelle ] && grep -qx 'ENABLE_NATIVE_RATE_PCM=1' "$1/config.sh" 2>/dev/null
}

# $1: the runtime's state folder, where native-pcm marks that this module set the property.
native_pcm_on() {
    [ "$(getprop highresaudio.enable)" != 1 ] || return 0
    resetprop -n highresaudio.enable 1 && [ "$(getprop highresaudio.enable)" = 1 ] && touch "$1/native-pcm"
}

native_pcm_off() {
    [ -f "$1/native-pcm" ] || return 0
    resetprop -d highresaudio.enable
    rm -f "$1/native-pcm"
}

# Each line of the runtime's events. $1: the module folder, $2: the state folder, $3: the line. Prints what to log.
native_pcm_event() {
    case "$3" in
        *'"kind":"hires-port-guard-installed"'*) touch "$2/hires-guard" ;;
        *'"kind":"ready"'*)
            native_pcm_wanted "$1" || return 0
            if [ ! -f "$2/hires-guard" ]; then
                echo "Native-rate PCM stays off: the hi-res port guard is not in the audio HAL."
            elif native_pcm_on "$2"; then
                echo "Native-rate PCM on: new tracks can take Fire OS's hi-res path."
            else
                echo "Native-rate PCM: could not set highresaudio.enable."
            fi
            ;;
    esac
}
