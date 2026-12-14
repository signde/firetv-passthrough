# FEL is ignored on Karat and unsupported Gazelle kernels. Reboot after changing.
ENABLE_FEL=1
# MVC 3D (Blu-ray 3D frame packing for players that support it) on supported Gazelle kernels. Off by
# default. Use the Fire TV AV app or set it here. 1: the helper is loaded
# idle at boot and active only during a player's 3D session. 0: nothing of it runs - no loader, no SELinux
# rules, the stock MVC decoder's permissions as they are. Reboot after changing. Updates keep these settings.
ENABLE_MVC3D=0
# MVC 3D, when enabled: let players feed the stock MVC decoder input (/dev/amstream_vbuf) without root.
# 0 = root only.
ENABLE_MVC3D_APP_DECODER=1
# Hide AC-4 decoder (Cube 3 only). Change in Fire TV AV, then reboot.
HIDE_AC4_DECODER=0
# Suppress the automatic missing-remote prompt at startup (Cube 3 only).
HIDE_REMOTE_PROMPT=0
# Bit-exact PCM (Cube 3 only; turn Zygisk on in Magisk first). 1: turns on Fire OS's hi-res PCM path, and apps'
# 16-bit stereo media tracks at 44.1 or 48 kHz and mono tracks are opened as float so they take it too, instead of
# Android's mixer and its resampling to 48 kHz. Multichannel PCM already takes this path. Reboot after changing.
ENABLE_BITEXACT_PCM=0
# Bit-exact PCM, mono movie tracks (the app marks them as movie content) while audio plays to HDMI. 0: the same
# samples left and right, so the receiver's sound modes apply (Dolby Surround steers them to the center speaker).
# 1: the center channel of 5.1, the other channels silent, as a receiver plays a 1.0 track. Other mono always goes
# left and right. Restart the app after changing.
ENABLE_BITEXACT_PCM_MONO_CENTER=0
# Cube 3 picture filters. 0 leaves the Fire OS setting alone at startup.
DISABLE_DEBLOCKING=0
ENABLE_TEMPORAL_NR=0
ENABLE_SHARPENING=0
DISABLE_EDGE_SMOOTHING=0
