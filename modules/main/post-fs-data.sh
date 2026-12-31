#!/system/bin/sh
# Magisk post-fs-data: before zygote and system_server. With MVC 3D on (the Action button) and its SELinux
# types not in the boot policy - a Magisk without a preinit partition ignores sepolicy.rule, as on Fire TV
# Cubes - sepolicy.rule is applied live here, where a policy reload cannot crash system_server, instead of by
# the loader once the system has settled (90 s after boot). The MVC rules are skipped with MVC 3D off.
MODDIR=${0%/*}
[ ! -e "$MODDIR/disable" ] || exit 0
[ -f "$MODDIR/config.sh" ] || exit 0
. "$MODDIR/config.sh"
if [ "${HIDE_AC4_DECODER:-0}" = 1 ] && [ "$(getprop ro.product.device)" = gazelle ]; then
    sh "$MODDIR/scripts/hide-ac4.sh" || log -t FireTVAV "Could not hide the AC-4 decoder"
fi
# After AC-4: both change the codec list.
if [ "${ENABLE_VC1_DECODER:-0}" = 1 ] && [ "$(getprop ro.product.device)" = gazelle ]; then
    sh "$MODDIR/scripts/vc1.sh" "$MODDIR" start
fi
if [ "${ENABLE_HDMI_INPUT_48K:-0}" = 1 ] && [ "$(getprop ro.product.device)" = gazelle ]; then
    sh "$MODDIR/scripts/hdmi-input-rate.sh" "$MODDIR" start
fi
if [ "${HIDE_REMOTE_PROMPT:-0}" = 1 ] && [ "$(getprop ro.product.device)" = gazelle ]; then
    . "$MODDIR/scripts/remote-prompt.sh"
    remote_apply 1 || log -t FireTVAV "Could not suppress the automatic remote prompt"
fi
. "$MODDIR/scripts/usb-direct.sh"
usb_direct_start "$MODDIR" || log -t FireTVAV "Could not turn on direct USB output"
usb_direct_companion
[ "$ENABLE_MVC3D" = 1 ] && [ -f "$MODDIR/sepolicy.rule" ] || exit 0
# already in the policy (Magisk applied sepolicy.rule)
(echo -n "u:object_r:firetv_mvc3d_device:s0" > /sys/fs/selinux/context) 2>/dev/null && exit 0
PATH=/data/adb/magisk:$PATH
. "$MODDIR/scripts/live-policy.sh"
if live_policy --apply "$MODDIR/sepolicy.rule"; then
    echo "MVC 3D SELinux rules applied before system_server" > "$MODDIR/video/mvc3d-policy.txt"
else
    echo "MVC 3D SELinux rules not applied early: the loader applies them after boot" > "$MODDIR/video/mvc3d-policy.txt"
fi
