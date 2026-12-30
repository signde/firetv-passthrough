#!/system/bin/sh
# Runs before Android builds its codec list. The bind mount disappears at reboot.
stock=/vendor/etc/media_codecs.xml
copy=$(mktemp /dev/firetv-av-codecs.XXXXXX) || exit 1
trap 'rm -f "$copy"' EXIT
# Match the known self-closing declaration. Leave unfamiliar or duplicate entries alone.
awk '
    /OMX[.]amlogic[.]audio[.]decoder[.]ac4/ { mentions++ }
    /^[[:space:]]*<MediaCodec name="OMX[.]amlogic[.]audio[.]decoder[.]ac4" type="audio\/ac4"[[:space:]]*\/>[[:space:]]*$/ { removed++; next }
    { print }
    END { if (removed != 1 || mentions != 1) exit 1 }
' "$stock" > "$copy" || exit 1
chmod 0644 "$copy" && chcon u:object_r:vendor_configs_file:s0 "$copy" &&
    mount -o bind "$copy" "$stock" || exit 1
# Keep the copy until reboot: nothing can be mounted over a deleted file, and vc1.sh adds to this list.
trap - EXIT
