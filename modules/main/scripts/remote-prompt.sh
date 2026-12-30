#!/system/bin/sh
# Javs identified this Fire OS switch in Tesseract VP. Only change the in-memory
# property. Magisk disable/removal then restores Fire OS behavior at the next boot.
remote_property=persist.sys.auto_pair_sys_service
remote_saved=/dev/firetv-av-auto-pair.original
remote_apply() {
    if [ "$1" = 1 ]; then
        if [ ! -f "$remote_saved" ]; then
            # Distinguish an absent property from an explicitly empty value.
            original=$(getprop "$remote_property" __absent__)
            case "$original" in
                ''|true|false|0|1|__absent__) ;;
                *) return 1 ;;
            esac
            (umask 077; echo "$original" > "$remote_saved.tmp") &&
                mv "$remote_saved.tmp" "$remote_saved" || return 1
        fi
        resetprop -n "$remote_property" false && [ "$(getprop "$remote_property")" = false ]
    elif [ -f "$remote_saved" ]; then
        if [ "$(getprop "$remote_property")" = false ]; then
            original=$(cat "$remote_saved") || return 1
            if [ "$original" = __absent__ ]; then
                resetprop -n --delete "$remote_property" || return 1
            else
                resetprop -n "$remote_property" "$original" || return 1
            fi
        fi
        rm -f "$remote_saved"
    fi
}
