#!/system/bin/sh
# Amlogic controls identified by en6ads. Use the driver's named operations
# so it handles the bit masks. Never take a path or a register from the APK.
pq_params=/sys/module/aml_media/parameters
pq_user=/sys/class/amvecm/pq_user_set
pq_debug=/sys/class/amvecm/debug
pq_options="DISABLE_DEBLOCKING ENABLE_TEMPORAL_NR ENABLE_SHARPENING DISABLE_EDGE_SMOOTHING"

pq_init() {
    pq_supported=0
    verify_video_device || return 0
    pq_supported=1
    pq_help=$(cat "$pq_user" 2>/dev/null)
    pq_debug_help=$(cat "$pq_debug" 2>/dev/null)
}

pq_available() {
    [ "$pq_supported" = 1 ] || return 1
    case "$1" in
        DISABLE_DEBLOCKING)
            [ -w "$pq_params/dnr_en" ] && grep -qx '[YN]' "$pq_params/dnr_en" ;;
        ENABLE_TEMPORAL_NR)
            [ -w "$pq_params/nr2_en" ] && grep -qx '[01]' "$pq_params/nr2_en" ;;
        ENABLE_SHARPENING)
            [ -w "$pq_user" ] && [ -w "$pq_debug" ] || return 1
            for suffix in en dis; do
                case "$pq_help" in *"sr0_pk_$suffix "*) ;; *) return 1 ;; esac
                case "$pq_debug_help" in *"sr lcti_$suffix "*) ;; *) return 1 ;; esac
            done ;;
        DISABLE_EDGE_SMOOTHING)
            [ -w "$pq_user" ] || return 1
            for op in dejaggy dering derec; do
                for suffix in en dis; do
                    case "$pq_help" in *"sr0_${op}_$suffix "*) ;; *) return 1 ;; esac
                done
            done ;;
        *) return 1 ;;
    esac
}

pq_apply() {
    case "$2" in 0|1) ;; *) return 1 ;; esac
    pq_available "$1" || return 1
    case "$1" in
        DISABLE_DEBLOCKING)
            if [ "$2" = 1 ]; then val=N; else val=Y; fi
            echo "$val" > "$pq_params/dnr_en" && grep -qx "$val" "$pq_params/dnr_en" ;;
        ENABLE_TEMPORAL_NR)
            echo "$2" > "$pq_params/nr2_en" && grep -qx "$2" "$pq_params/nr2_en" ;;
        ENABLE_SHARPENING)
            if [ "$2" = 1 ]; then mode=en; else mode=dis; fi
            echo "sr0_pk_$mode" > "$pq_user" && echo "sr lcti_$mode" > "$pq_debug" ;;
        DISABLE_EDGE_SMOOTHING)
            if [ "$2" = 1 ]; then mode=dis; else mode=en; fi
            for op in dejaggy dering derec; do
                echo "sr0_${op}_$mode" > "$pq_user" || return 1
            done ;;
    esac
}

pq_saved() {
    case "$1" in
        DISABLE_DEBLOCKING) echo "$DISABLE_DEBLOCKING" ;;
        ENABLE_TEMPORAL_NR) echo "$ENABLE_TEMPORAL_NR" ;;
        ENABLE_SHARPENING) echo "$ENABLE_SHARPENING" ;;
        DISABLE_EDGE_SMOOTHING) echo "$DISABLE_EDGE_SMOOTHING" ;;
    esac
}

pq_boot() {
    for key in $pq_options; do
        [ "$(pq_saved "$key")" = 1 ] || continue
        pq_apply "$key" 1 || echo "Fire TV AV could not apply $key" >&2
    done
}

pq_change() {
    previous=$(pq_saved "$1")
    case "$previous" in 0|1) ;; *) return 1 ;; esac
    [ "$previous" != "$2" ] || return 0
    if [ "$2" = 0 ] && ! pq_available "$1"; then
        # Allow clearing a saved override after a firmware change.
        sed -i "s/^$1=.*/$1=0/" "$MODDIR/config.sh"
        return
    fi
    if pq_apply "$1" "$2" && sed -i "s/^$1=.*/$1=$2/" "$MODDIR/config.sh"; then
        return 0
    fi
    pq_apply "$1" "$previous" || :
    return 1
}

pq_status() {
    if ! pq_available "$1"; then echo unavailable; return; fi
    case "$1" in
        DISABLE_DEBLOCKING) if grep -qx N "$pq_params/dnr_en"; then echo 1; else echo 0; fi ;;
        ENABLE_TEMPORAL_NR) cat "$pq_params/nr2_en" ;;
        *) echo saved ;; # No reliable readback from the scaler command interface.
    esac
}
