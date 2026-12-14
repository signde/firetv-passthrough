#!/system/bin/sh
# Turns on Fire OS's hi-res PCM path, read by apps' audio client and the audio policy. In memory only: Magisk
# disable or removal restores Fire OS behavior at the next boot.
resetprop -n highresaudio.enable 1 && [ "$(getprop highresaudio.enable)" = 1 ]
