#!/system/bin/sh
# Direct USB output (Cube 3, ENABLE_USB_DIRECT=1): a USB DAC gets hi-res stereo tracks at their own rate, past Android's
# mixer, by the same path as native-rate PCM. Fire OS knows only a mixed output for a USB DAC, so before
# Android starts, a copy of its USB audio list with a direct one is put over the original, until the next reboot. Fire
# OS's USB driver can't change over to a direct track by itself: src/gazelle-usb-direct.js does that in the audio
# service, and scripts/native-rate-pcm.sh keeps the whole path off without it.
#
# Android's volume for the DAC: its mixer applies it to ordinary sounds, and src/usb-volume.c to direct tracks. The
# remote's volume buttons change it, and so do a DAC's own buttons if it reports them.
#   USB_VOLUME_CONTROL=1: it starts low when this is switched on (4 of 30, -38 dB, Fire OS's own level for headphones),
#   and is the user's from then on. The buttons leave the volume of the display or receiver alone while the DAC is in use.
#   USB_VOLUME_CONTROL=0: a line output. Direct tracks play at full level, and the volume is held at the top, so that
#   ordinary sounds do too. Muting still works.
# Fire OS turns a USB headset down to 4 of 30 half a minute after every start. With an Amazon account from Europe it also
# doesn't let it go higher, and has no way to confirm a higher volume on a TV. Both are switched off here, in memory only:
# with direct USB output off they are back after a reboot.
#
# The copy says "line output" for USB_VOLUME_CONTROL=0. The driver code, the volume and the app all go by that, so a
# changed setting takes effect as a whole, at the next boot.
USB_POLICY=/vendor/etc/usb_audio_policy_configuration.xml
# The state folder of the audio runtime (scripts/dts-service.sh), and the Zygisk companion.
USB_RUNTIME=/dev/firetv_dtshd
USB_COMPANION=/data/adb/modules/firetv_native_pcm
USB_VOLUME_START=4
# The Fire OS builds this was tested on (ro.build.display.id). Add one only after testing it there.
USB_BUILDS='PS7718.5826N'
# Android's saved volumes for a USB DAC. The file usb-volume-before in the module folder has what they were before the
# first change here, as name=value, with null for none. They are put back when direct USB output is switched off, and
# when the module is disabled or removed in Magisk: else a line output would leave them at the top.
USB_VOLUMES='volume_music_usb_headset volume_music_usb_device'

# Fire OS's list with the direct output, and none but that of the drivers checked for it.
usb_direct_active() { grep -q 'name="usb_device direct"' "$USB_POLICY" 2>/dev/null; }
usb_line_output() { grep -q '<!-- line output -->' "$USB_POLICY" 2>/dev/null; }
# A tested build, with the list and the drivers whose code src/gazelle-usb-direct.js knows. $1: the file to check as the
# list.
usb_direct_known() {
    case " $USB_BUILDS " in *" $(getprop ro.build.display.id) "*) ;; *) return 1 ;; esac
    [ "$(getprop ro.product.device)" = gazelle ] && sha256sum -c - >/dev/null 2>&1 <<EOF
13f6bfaa10b9e77974b0e250fb59e4f583ce0a623766c8cfce1451c96f37afde  $1
f1820f9ec43b21bff1cdae339495561f9929fa8941df7b003010303c18bfcefe  /vendor/lib/hw/audio.usb.default.so
d664dc655acf5996df90c55722a32aa574b2da8a119d2ebd449e67f01d36649e  /vendor/lib/libalsautils.so
EOF
}
usb_setting() { sed -n "s/^$2=\([01]\)\$/\1/p" "$1/config.sh" 2>/dev/null | tail -n 1; }
# Whether direct USB output is to be on at the next boot. $1: the module folder.
usb_direct_wanted() {
    [ ! -e "$1/disable" ] && [ ! -e "$1/remove" ] &&
        [ "$(usb_setting "$1" ENABLE_NATIVE_RATE_PCM)" = 1 ] && [ "$(usb_setting "$1" ENABLE_USB_DIRECT)" = 1 ]
}

# From post-fs-data.sh, before the audio service and system_server start. $1: the module folder.
usb_direct_start() {
    usb_direct_wanted "$1" || return 0
    usb_direct_known "$USB_POLICY" || return 1
    note=
    [ "$(usb_setting "$1" USB_VOLUME_CONTROL)" != 0 ] || note='<!-- line output -->'
    # The formats stereo tracks may have, at the DAC's rates (left open: Android asks the driver). 32-bit is there for
    # every DAC: src/gazelle-usb-direct.js opens the best format of one that lacks it. A track in another format that the
    # DAC lacks goes to the mixer.
    # Not 16-bit: Fire OS lets Amazon Music on the hi-res path whatever the property says, and that app sends 16-bit at
    # 96 kHz. It would play direct at full level, or hang the audio service, before the audio runtime is ready about a
    # minute after boot, or without it. The Zygisk companion opens 16-bit tracks as 32-bit, only once the runtime is
    # ready. No app on Fire OS's own list is known to send 24- or 32-bit.
    formats=
    for format in 32_BIT 24_BIT_PACKED 8_24_BIT; do
        formats="$formats<profile name=\"\" format=\"AUDIO_FORMAT_PCM_$format\" channelMasks=\"AUDIO_CHANNEL_OUT_STEREO\"/>"
    done
    copy=$(mktemp /dev/firetv-av-usb.XXXXXX) || return 1
    sed -e "s|<mixPort name=\"usb_device output\" role=\"source\"/>|&<mixPort name=\"usb_device direct\" role=\"source\" flags=\"AUDIO_OUTPUT_FLAG_DIRECT\">$formats</mixPort>$note|" \
        -e 's|sources="usb_device output"|sources="usb_device output,usb_device direct"|' "$USB_POLICY" > "$copy" &&
        [ "$(grep -c 'usb_device direct' "$copy")" = 3 ] &&
        chmod 0644 "$copy" && chcon u:object_r:vendor_configs_file:s0 "$copy" &&
        mount -o bind "$copy" "$USB_POLICY" &&
        { resetprop -n audio.safemedia.bypass true || { umount "$USB_POLICY"; false; }; }
    result=$?
    rm -f "$copy"
    return "$result"
}

# From post-fs-data.sh, after that: the companion opens apps' tracks for a USB DAC as 32-bit only if the direct output is
# there, and not on another build or after a failure. It looks for that itself too: Magisk may start either one first.
usb_direct_companion() {
    if usb_direct_active && [ -e "$USB_COMPANION/active" ]; then
        touch "$USB_COMPANION/usb-direct"
    else
        rm -f "$USB_COMPANION/usb-direct"
    fi
}

# For the app. $1: the module folder, $2: the audio runtime's state folder. Prints the state of direct USB output and of
# its volume control: 1, 0, or unavailable; for the first also starting, or noguard. The runtime's files stay when it
# ends for good, as after a DAC that hangs the audio service. Fire OS's hi-res path is off then, and so is direct output.
usb_direct_status() {
    if usb_direct_active; then
        if [ ! -f "$2/ready" ]; then usb=starting
        elif [ ! -f "$2/usb-guard" ]; then usb=noguard
        elif [ "$(getprop highresaudio.enable)" != 1 ]; then usb=0
        else usb=1
        fi
        if usb_line_output; then echo "$usb,0"; else echo "$usb,1"; fi
    elif usb_direct_known "$USB_POLICY"; then
        control=$(usb_setting "$1" USB_VOLUME_CONTROL)
        echo "0,${control:-1}"
    else
        echo unavailable,unavailable
    fi
}

# The USB device that music goes to now: usb_headset, usb_device or nothing. music: from dumpsys audio.
usb_volume_device() {
    music=$(dumpsys audio </dev/null | sed -n '/^- STREAM_MUSIC:/,/^- STREAM_ALARM:/p')
    device=$(printf '%s\n' "$music" | sed -n 's/^ *Devices: *\(usb_[a-z]*\) *$/\1/p')
    case "$device" in usb_headset|usb_device) ;; *) device= ;; esac
}

# Its level there, from the same output.
usb_volume_now() { printf '%s\n' "$music" | sed -n "s/.*($device): \([0-9]*\).*/\1/p"; }

# Prints Android's saved volumes, a line name=value for each. Fails if they can't be read.
usb_volumes_read() {
    for name in $USB_VOLUMES; do
        value=$(settings get system "$name" </dev/null)
        case "$value" in null) ;; ''|*[!0-9]*) return 1 ;; esac
        echo "$name=$value"
    done
}

# Saves the volumes in $1, lines like those, and reads each one back: Android can ignore a change without an error. Fails
# if one of them isn't there then.
usb_volumes_write() {
    written=0
    while IFS='=' read -r name value; do
        if [ "$value" = null ]; then
            settings delete system "$name" </dev/null >/dev/null 2>&1
        else
            settings put system "$name" "$value" </dev/null >/dev/null 2>&1
        fi
        [ "$(settings get system "$name" </dev/null)" = "$value" ] || written=1
    done <<EOF
$1
EOF
    return "$written"
}

# Before the first change of Android's saved volumes. $1: the module folder. Fails if they can't be read.
usb_volume_keep() {
    [ ! -f "$1/usb-volume-before" ] || return 0
    before=$(usb_volumes_read) || return 1
    printf '%s\n' "$before" > "$1/usb-volume-before.new" && mv -f "$1/usb-volume-before.new" "$1/usb-volume-before"
}

# Puts them back, checked by reading them. The record goes then: a change after that is the user's, and the next boot has
# to leave it. If it failed, the record is there to try again. $1: the module folder.
usb_volume_restore() {
    usb_remote "$1" 0
    [ -f "$1/usb-volume-before" ] || return 0
    rm -f "$1/usb-volume"
    # The volume in use is only turned down here, as from a line output's. If it was higher before, it is again after the
    # next boot. Android saves it itself, a moment after a change. If it doesn't say what the volume is, this looks again,
    # and leaves it alone: it could be lower than the one before.
    failed=1
    # A write on the third attempt still needs a readback. The final pass must never set the volume.
    for try in 1 2 3 verify; do
        [ "$try" = 1 ] || sleep 1
        usb_volume_device
        if [ -z "$device" ]; then
            # Music goes elsewhere, or nowhere while the Cube sleeps; without that line there was no answer.
            case "$music" in *Devices:*) failed=0; break ;; esac
        else
            level=$(sed -n "s/^volume_music_$device=\([0-9]*\)\$/\1/p" "$1/usb-volume-before")
            level=${level:-$USB_VOLUME_START}
            now=$(usb_volume_now)
            if [ -n "$now" ]; then
                [ "$now" -gt "$level" ] || { failed=0; break; }
                [ "$try" != verify ] || break
                media volume --stream 3 --set "$level" </dev/null >/dev/null 2>&1
                continue
            fi
        fi
        # Without a write, three missing readings are enough.
        [ "$try" != 3 ] || break
    done
    if usb_volumes_write "$(cat "$1/usb-volume-before")" && [ "$failed" = 0 ]; then
        rm -f "$1/usb-volume-before"
    else
        log -t FireTVAV "Could not put back the volume of a USB DAC; kept its record to try again"
        return 1
    fi
}

# When native-rate PCM, direct USB output or its volume control has been switched in config.sh. The next boot then has
# the right volume before the first sound: low, or what it was before. A line output goes to the top only once it is one.
# On a Fire OS build without direct output nothing changes. $1: the module folder. If the low volume can't be saved for
# both kinds of DAC, both go back to what they were just before, and usb-volume stays as it was. A record made for this
# goes too then.
usb_volume_switched() {
    if ! usb_direct_wanted "$1" || ! { usb_direct_active || usb_direct_known "$USB_POLICY"; }; then
        usb_volume_restore "$1"
        return
    fi
    last=$(usb_volumes_read) || return 1
    [ -f "$1/usb-volume-before" ] && new=0 || new=1
    usb_volume_keep "$1" || return 1
    if usb_volumes_write "$(printf '%s\n' "$last" | sed "s/=.*/=$USB_VOLUME_START/")"; then
        rm -f "$1/usb-volume"
        return
    fi
    if ! usb_volumes_write "$last"; then
        log -t FireTVAV "Could not put back the volume of a USB DAC after a failed change"
    elif [ "$new" = 1 ]; then
        rm -f "$1/usb-volume-before"
    fi
    return 1
}

usb_save() { sed -i "s/^$2=.*/$2=$3/" "$1/config.sh" && [ "$(usb_setting "$1" "$2")" = "$3" ]; }

# $1: the module folder, $2: ENABLE_NATIVE_RATE_PCM, ENABLE_USB_DIRECT or USB_VOLUME_CONTROL, $3: 1 or 0. If switching on
# fails, as when the volumes can't be recorded or lowered, the setting goes back too, and the volumes have already
# (usb_volume_switched). Switching off stays: the volumes' record is there to try again at the next boot.
usb_direct_set() {
    previous=$(usb_setting "$1" "$2")
    if usb_save "$1" "$2" "$3" && usb_volume_switched "$1"; then return 0; fi
    if usb_direct_wanted "$1"; then
        usb_save "$1" "$2" "${previous:-0}"
    fi
    return 1
}

# Fire OS has the remote change the volume of the display or receiver itself, by infrared. For headphones and hearing
# aids on Bluetooth it takes that off the volume and mute buttons, but not for a USB DAC. So its equipment control is
# told here that a hearing aid is connected. Nothing else in Fire OS uses that state. Equipment control asks Bluetooth for
# the real one when it is told that a hearing aid is gone, or starts again.
# The file usb-remote in the module folder says that the state is from here. Without it, a real hearing aid is connected,
# and nothing is said about it.
# $1: the module folder, $2: 1 if the buttons are to leave the display or receiver alone, 0 for Fire OS as it is.
usb_remote() {
    [ "$2" = 1 ] || [ -f "$1/usb-remote" ] || return 0
    told=$(settings get secure hearing_aid_connected </dev/null)
    if [ "$2" = 1 ]; then
        [ "$told" != 1 ] && touch "$1/usb-remote" || return 0
    fi
    { [ "$2" = 0 ] && [ "$told" != 1 ]; } ||
        am broadcast -p com.amazon.tv.devicecontrol \
            -a android.bluetooth.hearingaid.profile.action.CONNECTION_STATE_CHANGED \
            --ei android.bluetooth.profile.extra.STATE $(($2 * 2)) </dev/null >/dev/null 2>&1 || return 1
    # Taken back: a state that stays now is a real one.
    [ "$2" = 1 ] || rm -f "$1/usb-remote"
}

# Puts the volume where it belongs, if music goes to a USB DAC now; fails otherwise. $1: the module folder. usb-volume
# there says that volume control has started low. Nothing is changed before Android's volumes are recorded, or if the
# audio runtime has no guard for direct output, which then never starts. A line output goes to the top only once direct
# output works, about a minute after boot.
usb_volume_check() {
    # Switched off, or the module disabled, since the last boot: the volume is Android's again.
    usb_direct_wanted "$1" || return 1
    usb_volume_device
    [ -n "$device" ] || return 1
    now=$(usb_volume_now)
    top=$(printf '%s\n' "$music" | sed -n 's/^ *Max: *\([0-9]*\) *$/\1/p')
    [ -n "$now" ] && [ -n "$top" ] || return 1
    state=$(usb_direct_status "$1" "$USB_RUNTIME")
    if [ "${state%,*}" = noguard ]; then
        usb_remote "$1" 0
        return 0
    fi
    usb_volume_keep "$1" || return 1
    if usb_line_output; then
        rm -f "$1/usb-volume"
        usb_remote "$1" 0
        # Volume control switched on since the boot: the low volume saved for the next one is to stay.
        [ "$(usb_setting "$1" USB_VOLUME_CONTROL)" = 0 ] && [ "${state%,*}" = 1 ] || return 0
        [ "$now" != "$top" ] && ! printf '%s\n' "$music" | grep -q '^ *Muted: true' || return 0
        media volume --stream 3 --set "$top" </dev/null >/dev/null 2>&1
    else
        usb_remote "$1" 1
        [ ! -f "$1/usb-volume" ] || return 0
        if [ "$now" -gt "$USB_VOLUME_START" ]; then
            media volume --stream 3 --set "$USB_VOLUME_START" </dev/null >/dev/null 2>&1 || return 1
            # Low only if Android says so too; else this is tried again.
            usb_volume_device
            now=$(usb_volume_now)
            [ -n "$device" ] && [ "${now:-$top}" -le "$USB_VOLUME_START" ] || return 1
        fi
        touch "$1/usb-volume"
    fi
}

# The same while Android is still taking up a DAC that is there: at boot, or just plugged in. Without one, the remote is
# Fire OS's again.
usb_volume_settle() {
    tries=0
    while [ "$tries" -lt 15 ] && usb_direct_wanted "$1" && grep -q 'USB-Audio' /proc/asound/cards; do
        ! usb_volume_check "$1" || return 0
        sleep 1
        tries=$((tries + 1))
    done
    usb_remote "$1" 0
}

# Has usb_volume_run look again a few times: equipment control goes back to the real state some seconds after it or
# Bluetooth starts, and Android takes a moment to notice that a DAC is gone.
usb_volume_later() { for pause in 5 10 20 30; do sleep "$pause"; echo again; done > "$events" & }

usb_boot_wait() { while [ "$(getprop sys.boot_completed)" != 1 ]; do sleep 1; done; }

# From service.sh: keeps the volume and the remote right, at boot and when a DAC is plugged in or out; the volume of a
# line output also after each change. An adapter that reports an empty headphone jack gets music only while something is
# in it, and Android logs each change of that. $1: the module folder.
usb_volume_run() {
    if ! usb_direct_active; then
        # Switched off, or a Fire OS it isn't made for: nothing of it stays.
        [ -f "$1/usb-volume-before" ] || return 0
        usb_boot_wait
        usb_volume_restore "$1"
        return
    fi
    events=/dev/firetv_usb_volume tab=$(printf '\t')
    rm -f "$events"
    mkfifo "$events" || return 1
    changes= devices=
    trap 'kill $changes $devices 2>/dev/null; rm -f "$events"' EXIT
    trap 'exit 0' TERM INT HUP
    usb_boot_wait
    usb_volume_keep "$1" || log -t FireTVAV "Could not record the volume of a USB DAC; it stays as it is until that works"
    mkdir -p "$USB_RUNTIME"
    logcat -b events -b system -v raw -T 1 -s volume_changed am_proc_start UsbAlsaDevice > "$events" 2>/dev/null &
    changes=$!
    /data/adb/magisk/busybox inotifyd - /dev/snd:nd "$1:nd" "$USB_RUNTIME:n" > "$events" 2>/dev/null &
    devices=$!
    usb_volume_later
    {
        usb_volume_settle "$1"
        while read -r event; do
            case "$event" in
                again) usb_volume_check "$1" || usb_remote "$1" 0 ;;
                # The music volume: [stream, before, now, top, by whom]. After the low start it is the user's.
                '[3,'*) [ -f "$1/usb-volume" ] || usb_volume_check "$1" ;;
                # An app that starts: [user, process, app, name, ...].
                *,com.amazon.tv.devicecontrol,*|*,com.android.bluetooth,*) usb_volume_later ;;
                # A sound device that plays, new or gone, or something in the jack of one.
                [nd]*pcmC*p|'OUTPUT JACK connected: true') usb_volume_settle "$1"; usb_volume_later ;;
                # The jack is empty: Android takes music off the DAC in a moment.
                'OUTPUT JACK connected: false') sleep 1; usb_volume_check "$1" || usb_remote "$1" 0; usb_volume_later ;;
                # The audio runtime is ready, with or without its guard.
                n*"$tab"ready) usb_volume_settle "$1" ;;
                # The module disabled or removed in Magisk, which starts nothing of it at the next boot; or not after all.
                n*"$tab"disable|n*"$tab"remove) usb_volume_restore "$1" ;;
                d*"$tab"disable|d*"$tab"remove) usb_volume_switched "$1"; usb_volume_settle "$1" ;;
            esac
        done
    } < "$events"
}

# From a computer, as root: sh usb-direct.sh on, off, line or volume. Reboot after it.
if [ "${0##*/}" = usb-direct.sh ]; then
    case "$1" in
        on) usb_direct_set "${0%/*}/.." ENABLE_USB_DIRECT 1 ;;
        off) usb_direct_set "${0%/*}/.." ENABLE_USB_DIRECT 0 ;;
        line) usb_direct_set "${0%/*}/.." USB_VOLUME_CONTROL 0 ;;
        volume) usb_direct_set "${0%/*}/.." USB_VOLUME_CONTROL 1 ;;
        *) echo "usb-direct.sh on|off|line|volume"; exit 2 ;;
    esac && echo "Reboot to apply." || { echo "Could not change it."; exit 1; }
fi
