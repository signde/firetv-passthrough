#!/system/bin/sh
# VC-1 for apps on Cube 3. The decoder is in the firmware, but Fire OS does not list it, and its media libraries do
# not know the video type. "start" runs before Android builds its codec list. It puts changed copies of four libraries
# and of the codec list over the originals, and sets one property. All of it disappears at reboot.
#   vc1.sh MODULE start    apply it
#   vc1.sh MODULE status   print 1 (listed), 0 (not listed), failed, or unavailable (not for this Fire OS build)
MODDIR=$1
codecs=/vendor/etc/media_codecs.xml
hidden=/vendor/etc/media_codecs_ext.xml
work=$MODDIR/vc1
name=OMX.amlogic.wvc1.decoder.awesome
# The Fire OS builds this was tested on, separated by spaces. Another build can have the same libraries.
builds="PS7718.5826N"
# What a list of changes has to name, once each and in this order (tools/make-vc1-patch.py): the libraries the changes
# rely on, and those that change.
contents=" need:/system/lib/libstagefright_foundation.so need:/system/lib/vndk-28/libstagefright_foundation.so\
 need:/vendor/lib/libomx_framework_alt.so need:/vendor/lib/libOmxVideo.so\
 file:/system/lib/vndk-28/libstagefright_omx.so file:/system/lib/vndk-28/libstagefright_omx_utils.so\
 file:/system/lib/libstagefright_omx_utils.so file:/system/lib/libstagefright.so"
# Amlogic's decoder sends VC-1 to an old overlay layer, unlike all other video, and crashes there on the first picture.
# With this property set to 1 it leaves VC-1 on the usual path. Nothing but WMV and MJPEG video is treated the same way.
path_property=vendor.media.omx.display_mode.debug
# Two of the libraries have the same name in different folders.
copy_of() { echo "$work/files/$(echo "${1#/}" | tr / _)"; }
digest() { set -- $(sha256sum "$1" 2>/dev/null); echo "$1"; }
# Puts a copy over a file, with the same SELinux label.
replace() {
    label=$(ls -Zd "$2") || return 1
    label=${label#*u:object_r:}
    label=u:object_r:${label%% *}
    chmod 0644 "$1" && chcon "$label" "$1" && mount -o bind "$1" "$2"
}

tested_build() {
    case " $builds " in *" $(getprop ro.build.display.id) "*) return 0 ;; esac
    return 1
}

# The changes for the libraries this Fire OS version has, in their stock (1) or changed (2) form. The list has to be
# complete, and every file named there has to match.
changes_for() {
    for list in "$MODDIR"/src/vc1/*.patch; do
        [ -f "$list" ] || continue
        fits=1
        named=
        while read -r what file stock changed; do
            case "$what" in
                need) want=$stock ;;
                file) if [ "$1" = 2 ]; then want=$changed; else want=$stock; fi ;;
                *) continue ;;
            esac
            [ -n "$want" ] && [ "$(digest "$file")" = "$want" ] || { fits=0; break; }
            named="$named $what:$file"
        done < "$list"
        if [ "$fits" = 1 ] && [ "$named" = "$contents" ]; then echo "$list"; return 0; fi
    done
    return 1
}

if [ "$2" = status ]; then
    if grep -q "\"$name\"" "$codecs" 2>/dev/null; then
        # Without the changed libraries, Android leaves the decoder out. Without the property, it crashes.
        if changes_for 2 >/dev/null && [ "$(getprop "$path_property")" = 1 ]; then echo 1; else echo failed; fi
    elif ! tested_build || ! grep -q "\"$name\"" "$hidden" 2>/dev/null || ! changes_for 1 >/dev/null; then echo unavailable
    elif [ -e "$work/failed" ]; then echo failed
    else echo 0
    fi
    exit 0
fi
[ "$2" = start ] || exit 2

mounted=
property_touched=
undo() {
    for place in $mounted; do umount "$place"; done
    if [ -n "$property_touched" ]; then
        if [ -n "$property_before" ]; then resetprop -n "$path_property" "$property_before"
        elif [ -n "$(getprop "$path_property")" ]; then resetprop -n --delete "$path_property"
        fi
    fi
    rm -rf "$work/files"
    rm -f "$work/starting"
    echo "$*" > "$work/failed"
    log -t FireTVAV "Could not add the VC-1 decoder: $*"
    exit 1
}
mkdir -p "$work" || exit 1
# Android's start-up needs these libraries. If the last start with them did not finish, stay off until the user
# chooses again. service.sh removes this mark once Android is up.
[ ! -e "$work/starting" ] || undo "the last start did not finish"
[ ! -e "$work/failed" ] || exit 1
tested_build || undo "not tested on this Fire OS build"
list=$(changes_for 1) || undo "no changes for this Fire OS version"
grep -q "\"$name\"" "$hidden" || undo "no VC-1 decoder"
rm -rf "$work/files"
mkdir "$work/files" || undo "no space"

# Libraries: copy, change the listed bytes, and use the copies only if all are exactly the tested result.
while read -r what a b c; do
    case "$what" in
        file)
            copy=$(copy_of "$a")
            cp "$a" "$copy" || undo "copying $a" ;;
        edit)
            bytes=
            while [ -n "$c" ]; do
                rest=${c#??}
                bytes="$bytes\\$(printf %03o "0x${c%"$rest"}")"
                c=$rest
            done
            printf "$bytes" | dd of="$copy" bs=1 seek="$a" conv=notrunc 2>/dev/null || undo "changing ${copy##*/}" ;;
    esac
done < "$list"

# Codec list: add the decoder with the limits Fire OS gives its MPEG-2 decoder, which has the same ones in the vendor's
# hidden list. Leaving out adaptive playback makes a player start a fresh decoder for each video.
awk -v name="$name" '
    /<MediaCodec / && index($0, "\"" name "\"") { mentions++ }
    /<Decoders>/ { lists++ }
    { print }
    /<Decoders>/ && lists == 1 {
        print "        <MediaCodec name=\"" name "\" type=\"video/wvc1\" >"
        print "            <Limit name=\"size\" min=\"64x64\" max=\"1920x1088\" />"
        print "            <Limit name=\"alignment\" value=\"2x2\" />"
        print "            <Limit name=\"block-size\" value=\"16x16\" />"
        print "            <Limit name=\"blocks-per-second\" min=\"1\" max=\"972000\" />"
        print "            <Limit name=\"bitrate\" range=\"1-300000000\" />"
        print "            <Limit name=\"concurrent-instances\" max=\"1\" />"
        print "        </MediaCodec>"
    }
    END { if (!lists || mentions) exit 1 }
' "$codecs" > "$work/files/codecs" || undo "unfamiliar codec list"

while read -r what file stock changed; do
    [ "$what" != file ] || [ "$(digest "$(copy_of "$file")")" = "$changed" ] || undo "$file is not as expected"
done < "$list"

touch "$work/starting" || undo "no space"
while read -r what file stock changed; do
    [ "$what" = file ] || continue
    replace "$(copy_of "$file")" "$file" || undo "replacing $file"
    mounted="$file $mounted"
done < "$list"
property_before=$(getprop "$path_property")
property_touched=1
resetprop -n "$path_property" 1 && [ "$(getprop "$path_property")" = 1 ] || undo "choosing the picture path"
replace "$work/files/codecs" "$codecs" || undo "replacing the codec list"
