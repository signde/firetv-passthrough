#!/system/bin/sh
# Invoked only by settings-event.sh. Never accept shell text, URLs or paths from the app.
set -eu
umask 077
base=/data/adb
live=$base/modules
pending=$base/modules_update
main=firetv_passthrough
pcm=firetv_native_pcm
mod=$live/$main
bridge=content://net.signde.firetvav.bridge
magisk=$base/magisk/magisk

reply() {
    /system/bin/content call --user 0 --uri "$bridge" --method progress --arg "$token:$1" >/dev/null
}
idle() {
    [ ! -e "$1/disable" ] && [ ! -e "$1/remove" ] && [ ! -e "$1/update" ]
}
verify_stage() {
    dir=$pending/$1
    grep -qx "id=$1" "$dir/module.prop" &&
        grep -qx "versionCode=$code" "$dir/module.prop" &&
        (cd "$dir" && sha256sum -c payload.sha256 >/dev/null 2>&1) || return 1
    # An install must preserve every existing user switch.
    for setting in $(grep -E '^[A-Z0-9_]+=[01]$' "$live/$1/config.sh"); do
        grep -Fxq "$setting" "$dir/config.sh" || return 1
    done
}
cleanup() {
    trap - EXIT HUP INT TERM
    if [ -n "$attempted" ]; then
        # Magisk also changes the live module.prop and update marker before reboot.
        for module in $attempted; do
            if ! rm -rf "$pending/$module" ||
               ! cp -p "$tmp/$module.prop" "$live/$module/module.prop" ||
               ! rm -f "$live/$module/update"; then
                error=repair
            fi
        done
    fi
    [ -z "$tmp" ] || [ "$error" = repair ] || rm -rf "$tmp"
    if [ -n "$error" ]; then
        echo "Stopped at $error" >&2
        reply "$error" || :
    fi
}
copy_asset() {
    # Copy to private, root-owned storage before authentication. Bound the copy
    # even if the app dies or sends too much data.
    /system/bin/content read --user 0 --uri "$bridge/$1" | head -c "$2" > "$tmp/$1"
}
install_one() {
    [ ! -e "$pending/$1" ] && idle "$live/$1" || return 1
    cp -p "$live/$1/module.prop" "$tmp/$1.prop"
    attempted="$1 $attempted"
    "$magisk" --install-module "$tmp/$2" >&2
    verify_stage "$1"
}

exec 9>/dev/firetv-av-update.lock
flock -n 9 || exit 1
claim=$(/system/bin/content call --user 0 --uri "$bridge" --method claim)
record=$(printf '%s\n' "$claim" | sed -n 's/^Result: Bundle\[{value=\([a-f0-9-]\{36\}:[a-f0-9]\{64\}:[a-z]*\)}\]$/\1/p')
[ -n "$record" ] || exit 1
token=${record%%:*}
digest=${record#*:}
digest=${digest%:*}
mode=${record##*:}
case "$mode" in single|pair) ;; *) exit 1 ;; esac
attempted=
tmp=
error=busy
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
reply verifying
# Keep an error log in root-only, volatile storage for diagnosis.
exec 2>/dev/firetv-av-update.log
error=firmware
[ "$(getprop ro.product.device)" = gazelle ] && [ "$(getprop ro.build.version.sdk)" = 28 ] || exit 1
error=package
[ "$(pm path net.signde.firetvav 2>/dev/null)" = package:/system/app/FireTVAV/FireTVAV.apk ] || exit 1
error=busy
idle "$mod" || exit 1
[ ! -d "$pending" ] || [ -z "$(ls -A "$pending")" ] || exit 1
error=companion
if [ -d "$live/$pcm" ] && [ ! -f "$live/$pcm/disable" ]; then
    [ "$mode" = pair ] && idle "$live/$pcm" && [ -s "$live/$pcm/module.prop" ] || exit 1
else
    [ "$mode" = single ] || exit 1
fi
error=space
[ "$(df -k /data | tail -1 | awk '{print $4}')" -ge 262144 ] || exit 1
error=verify
tmp=$(mktemp -d "$base/ftav-update.XXXXXX")
copy_asset manifest 32769
copy_asset main.zip 67108865
if [ "$mode" = pair ]; then copy_asset pcm.zip 4194305; fi
current=$(sed -n 's/^versionCode=//p' "$mod/module.prop")
version=$(sed -n 's/^version=//p' "$mod/module.prop" | sed 's/-experimental$//')
code=$(CLASSPATH="$mod/bin/FireTVAV.apk" /system/bin/app_process /system/bin net.signde.firetvav.Release \
    "$tmp" "$digest" "$current" "$version" "$mode")
case "$code" in ''|*[!0-9]*) exit 1 ;; esac
if [ "$mode" = pair ]; then
    [ "$code" -gt "$(sed -n 's/^versionCode=//p' "$live/$pcm/module.prop")" ] || exit 1
fi
error=firmware
. "$mod/verify-firmware.sh"
verify_firmware "$mod" || exit 1
unzip -p "$tmp/main.zip" "firmware/$FIRMWARE_PROFILE.sha256" > "$tmp/profile"
[ -s "$tmp/profile" ] && sha256sum -c "$tmp/profile" >/dev/null 2>&1 || exit 1
error=install
reply staging
install_one "$main" main.zip
cmp "$pending/$main/bin/FireTVAV.apk" "$pending/$main/system/app/FireTVAV/FireTVAV.apk"
if [ "$mode" = pair ]; then install_one "$pcm" pcm.zip; fi
printf '%s\n' "$code:$mode" > "$pending/$main/updated-from-app"
attempted=
error=
rm -rf "$tmp" && tmp=
reply rebooting || :
sync
/system/bin/reboot || reply manual
