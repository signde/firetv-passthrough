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
# Let apps use the firmware's VC-1 decoder, which Fire OS hides (Cube 3 only). VC-1 is the video format of many older
# Blu-rays. Change in Fire TV AV, then reboot.
ENABLE_VC1_DECODER=0
# Suppress the automatic missing-remote prompt at startup (Cube 3 only).
HIDE_REMOTE_PROMPT=0
# Native-rate PCM over HDMI (Cube 3 only). 1: turns on Fire OS's hi-res PCM path once the audio runtime is ready,
# about a minute after boot. Apps' float stereo and 32-bit or above-48 kHz PCM then play to HDMI at their own rate
# instead of through Android's mixer and its resampling to 48 kHz. Multichannel PCM takes this path either way.
# 16-bit stereo at 44.1 or 48 kHz and mono need the Zygisk companion module (README). Change in Fire TV AV or here,
# then reboot.
ENABLE_NATIVE_RATE_PCM=0
# Show active audio in Amazon Developer Tools > Advanced Options (Cube 3 only).
ENABLE_AUDIO_OVERLAY=0
# Cube 3 picture filters. 0 leaves the Fire OS setting alone at startup.
DISABLE_DEBLOCKING=0
ENABLE_TEMPORAL_NR=0
ENABLE_SHARPENING=0
DISABLE_EDGE_SMOOTHING=0
# Experimental. Reboot after changing. Only active during participating player sessions.
ENABLE_CHROMA_POSITION=0
ENABLE_PROGRESSIVE_BYPASS=0
