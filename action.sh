#!/system/bin/sh
if [ "$(getprop ro.product.device)" != gazelle ]; then
    echo "The Fire TV AV app is only available on the Fire TV Cube 3."
    exit 0
fi
am start --user 0 -n net.signde.firetvav/.SettingsActivity
