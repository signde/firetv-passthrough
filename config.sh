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
# Show active audio in Amazon Developer Tools > Advanced Options (Cube 3 only).
ENABLE_AUDIO_OVERLAY=0
# Cube 3 picture filters. 0 leaves the Fire OS setting alone at startup.
DISABLE_DEBLOCKING=0
ENABLE_TEMPORAL_NR=0
ENABLE_SHARPENING=0
DISABLE_EDGE_SMOOTHING=0
