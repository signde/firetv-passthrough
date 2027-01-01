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
# Let apps use the firmware's VC-1 decoder, which Fire OS hides (Cube 3, PS7718.5826N only). VC-1 is the video format of many older
# Blu-rays. Change in Fire TV AV, then reboot.
ENABLE_VC1_DECODER=0
# Suppress the automatic missing-remote prompt at startup (Cube 3 only).
HIDE_REMOTE_PROMPT=0
# Native-rate PCM (Cube 3 only). 1: turns on Fire OS's hi-res PCM path once the audio runtime is ready,
# about a minute after boot. Apps' float stereo and 32-bit or above-48 kHz PCM then play to HDMI at their own rate
# instead of through Android's mixer and its resampling to 48 kHz. Multichannel PCM takes this path either way.
# 16-bit stereo at 44.1 or 48 kHz and mono need the Zygisk companion module (README). Change in Fire TV AV or here,
# then reboot.
ENABLE_NATIVE_RATE_PCM=0
# Direct USB output, part of native-rate PCM (Cube 3 only). 1: a USB DAC gets hi-res stereo PCM at its own rate too.
# While such a track plays it has the DAC to itself, and other sounds are not heard. Change in Fire TV AV, or run
# scripts/usb-direct.sh on or off, which also takes care of the DAC's volume; then reboot.
ENABLE_USB_DIRECT=0
# Volume of a USB DAC, with direct USB output on. 1: Android's volume, which the remote's volume buttons change; they
# leave the display or receiver alone while the DAC is in use. It starts low, at 4 of 30, when this is switched on. 0: a
# line output, always at full level. Turn the amplifier down first. The DAC's own volume is never changed. Change in
# Fire TV AV, or run scripts/usb-direct.sh volume or line; then reboot.
USB_VOLUME_CONTROL=1
# Sound of the HDMI input to a USB DAC (Cube 3, PS7718.5826N only). 1: the HDMI input always runs at 48 kHz. Fire OS opens it at
# 8 kHz with many USB DACs, and most of the sound is lost. Change in Fire TV AV, then reboot.
ENABLE_HDMI_INPUT_48K=0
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
# PS7718 only. 1: let players skip the deinterlacer for progressive 1080p H.264, 8-bit HEVC, AV1 and MPEG-2, where
# it moves the color half a line up. Change in Fire TV AV (Allow deinterlacer bypass for 1080p), or here, and reboot.
ENABLE_PROGRESSIVE_BYPASS_1080P=0
# PS7718 only. 1: blend the color of compressed video between pixels, as for other video. Fire OS repeats it, which moves
# it half a pixel to the right. Dolby Vision stays as it is. Change in Fire TV AV (Horizontal chroma position), or here
# and reboot.
ENABLE_HORIZONTAL_CHROMA=0
# PS7718 only. 1: let players switch off Fire OS's color noise filter for their 4K video. It smooths small differences
# in color, film grain included. Change in Fire TV AV (Allow color noise filter bypass for 4K), or here, and reboot.
ENABLE_COLOR_FILTER_BYPASS=0
# PS7718 only. 1: convert the color of DVDs and other SD video for HD and 4K outputs. Fire OS sends it unchanged, and the
# display shows reds and greens off. HD video, HDR and Dolby Vision stay as they are. Change in Fire TV AV (Correct DVD
# colors), or here and reboot.
ENABLE_DVD_COLOR=0
# PS7718 only. 1: send HDR10 and HLG over HDMI as 4:2:2 with 12 bits. For a Dolby Vision display Fire OS
# picks an 8-bit format and keeps it for HDR10 too. Change in Fire TV AV (Full HDR10 bit depth), or here and reboot.
ENABLE_FULL_HDR10_DEPTH=0
# PS7718 only. 1: show 1080p AV1 with all 10 bits. Fire OS rounds it to 8, but not at 4K. Video that an app plays in its
# own window stays as it is. Change in Fire TV AV (Full AV1 bit depth), or here and reboot.
ENABLE_FULL_AV1_DEPTH=0
# PS7718 only. 1: correct display-led Dolby Vision, which leaves the Cube slightly too dark, mostly near
# black. Change in Fire TV AV (Correct Dolby Vision brightness), or here and reboot.
ENABLE_DV_BLACK_LEVEL=0
# PS7718 only. 1: send the film's own Dolby Vision levels and trims to the display. Fire OS
# leaves some out. Applies when the display does the Dolby Vision processing (display-led). Change in
# Fire TV AV (Restore DV levels), or here and reboot.
ENABLE_DV_FILM_LEVELS=0
# With the above: level 5 tells the display where the black bars are. 0: send zeros instead.
ENABLE_DV_LEVEL5=1
# Set level 5 to 0 while a menu, or a subtitle, is on screen, so the display can show it in the black bars.
# The player has to report them. While a player that doesn't is on screen, either one keeps level 5 at 0.
# This includes the bars added around cropped video, below.
ENABLE_DV_LEVEL5_MENU_ZERO=1
ENABLE_DV_LEVEL5_SUBTITLE_ZERO=1
# Add the bars around cropped video (such as 3840x1600) to level 5, so they stay dark. On its own: also with
# ENABLE_DV_LEVEL5=0. Turn off if the display crops or shifts the picture.
ENABLE_DV_LEVEL5_CROPPED=1
# 1: send level 6 (the film's HDR10 brightness values) too. p3i's CoreELEC leaves it out.
ENABLE_DV_LEVEL6=0
