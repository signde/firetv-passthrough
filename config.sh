# FEL is ignored on Karat and unsupported Gazelle kernels. Reboot after changing.
ENABLE_FEL=1
# MVC 3D (Blu-ray 3D frame packing for players that support it) on supported Gazelle kernels. Off by
# default; the module's Action button in the Magisk app switches it (or set it here). 1: the helper is loaded
# idle at boot and active only during a player's 3D session. 0: nothing of it runs - no loader, no SELinux
# rules, the stock MVC decoder's permissions as they are. Reboot after changing. Updates keep these settings.
ENABLE_MVC3D=0
# MVC 3D, when enabled: let players feed the stock MVC decoder input (/dev/amstream_vbuf) without root.
# 0 = root only.
ENABLE_MVC3D_APP_DECODER=1
# Hide AC-4 decoder (Cube 3 only). Press Right in the Action menu to toggle, then reboot.
HIDE_AC4_DECODER=0
