# MVC 3D player interface

MVC 3D is off by default: the module's Action button in the Magisk app switches it on or off (it sets
`ENABLE_MVC3D` in `config.sh`; updates keep it). Switched off while the loader is still starting (at boot), the
button waits until the loader is done, under its lock, and unloads what it loaded. Switched on (and after a reboot) the module loads the MVC 3D
helper (`mvc3d.ko`, PS7718.5826N so far) at boot after its firmware guards, and exposes `/dev/mvc3dhw` to Android
apps the same way as `/dev/dvfel` (its own SELinux type, mode 0666). Its SELinux rules come from
`sepolicy.rule`; where Magisk does not apply that file (no preinit partition, as on Fire TV Cubes),
`post-fs-data.sh` applies it before system_server starts. No package allowlist or player root grant is
needed for the device. With `ENABLE_MVC3D=0` nothing of it runs: no loader, no SELinux rules, and the stock MVC
decoder's permissions are left as they are.

Loaded and idle, the helper is on no HDMI, video or decoder path: no probes are registered. Opening the device
or reading its status does not start anything. A session belongs to the open file description that started it:

- `MVC3D_HW_START` (`struct mvc3d_hw_start`: one view's `width` x `height`, 1920x1080 or 1280x720, `mode`
  `MVC3D_HW_FP` or `MVC3D_HW_2D`): claims the helper (`EBUSY` if another file owns it or another player's
  decoder is still open). It registers the session's probes (the MVC decoder's allocations; for frame packing
  the HDMI mode set, ENCP, VSIF, HDCP, DRM plane, video window and five instruction fixes), saves the display
  (HDMI mode, colour attribute, UI planes, video layer, `framepacking_support`, Dolby Vision settings),
  switches to 1080p24 frame packed and waits until frame packing is on (`EIO` and everything put back if it
  does not come on), hides the UI planes (or, for a player that asks, shows the UI over both eyes: below) and
  routes `decoder.h264mvc` through the helper to amvideo. It takes 3-6 s. Returns `gen`, `reserved[0] =
  MVC3D_HW_F_DIRECT` and `reserved[1] = MVC3D_HW_F_UI3D` when the UI is over both eyes (0: hidden).
- The player feeds the stock hardware MVC decoder (`amvdec_h264mvc`) itself - libmvc3dplay's hardware path
  (djnice's [vlc-fel-android](https://github.com/djnice/vlc-fel-android), `libmvc3dplay/src/mvc3dhw.c`) - and
  then, per decoded picture: `MVC3D_HW_WAIT` (the next picture, with its `gen`), `MVC3D_HW_PRESENT` (show it
  from the vsync nearest `due_ns`, `CLOCK_MONOTONIC`) or `MVC3D_HW_RELEASE` (drop it). `MVC3D_HW_FLUSH` drops
  everything queued (a seek) and returns the new `gen`.
- `MVC3D_HW_SET_EYES` (`__u32`, frame packed sessions, also while playing): `MVC3D_HW_EYES_RIGHT_FIRST` when the
  stream's base view is the right eye (Matroska `StereoMode` 14, "both eyes laced, right eye first", from a
  Blu-ray playlist's `MVC_Base_view_R_flag`), or to let the viewer flip the eyes; `MVC3D_HW_EYES_LEFT_FIRST`
  back. It sets the MVC decoder's own `view_mode` (2: right first, 3: left first), as CoreELEC's Kodi does,
  from the next decoded picture on. Every start is left first.
- The last close of the file (also when the player crashes): the display put back as it was before, the route
  back to default, the session's probes removed - idle again.

The switch to frame packing and back is one HDMI mode change each (when the mode name stays the same, e.g.
1080p24hz to frame packed 1080p24hz, it goes through `dummy_l` as Android does, not through a second HDMI mode),
and the picture is held black meanwhile: the HDMI driver's video mute, on a path of its own, from just before the
mode change until the session's first picture is shown, and from the stop until the 2D mode is back. The display
never shows the frames in between; the signal and its 3D VSIF are not interrupted by it.

`read()` returns one status line, `armed=N on=N started=N ui3d=N`. Writing `arm` arms frame packing (and
registers the HDMI probes) until that file is closed, for players that set the HDMI mode themselves.

Menus and subtitles (1080p frame packing): the frame is 1920x2205 (left eye lines 0-1079, 45 blank lines,
right eye 1125-2204) while Android still composes its UI at 1920x1080. A player that draws its UI once per eye,
as Kodi does in frame packed mode, asks for the UI over both eyes with `reserved[1] = MVC3D_HW_F_UI3D` in its
`MVC3D_HW_START`: the helper then stretches the UI planes over the whole frame (2205/1080), so UI rows 0-529
land in the left eye and rows 551-1080 in the right eye (each screen row y at y x 1080/2205, and 1125 x
1080/2205 = 551 lower for the right eye); the player shifts each copy sideways by the same amount in opposite
directions for depth. Granted: `reserved[1] = MVC3D_HW_F_UI3D` back. A player that leaves `reserved[1]` 0 (as
libmvc3dplay does) gets the UI hidden for the session, as before. `ui_3d=0` (module parameter) refuses it for
every player.

The UAPI is in `src/mvc3d/ps7718/mvc3d_uapi.h` (the same ABI as djnice's S905X4 module).

Feeding the decoder needs `/dev/amstream_vbuf`, which apps cannot open on stock Fire OS. With
`ENABLE_MVC3D_APP_DECODER=1` (default) the module lets app domains open it too (an allow rule for its stock
SELinux type, and world read/write if it lacks it), so a player does this in-process; with 0, players need root
for it. This widens the stock decoder's input to every app. The 3D type that frame packing needs is set by the
helper itself (amvideo's `threedim_mode` attribute), so players do not need `/dev/amvideo`.

Access is intentionally available to all apps, as for `/dev/dvfel`: an app can claim a session and switch the
HDMI output; this is not a security boundary against hostile apps. No global SELinux permissive mode is used.

Not covered by an automated test. Hardware-tested on a Fire TV Cube 3rd gen (PS7718.5826N) through Wholphin
FEL's in-app player, with a NexiGo PJ08 projector and a Panasonic VT50 plasma: Avatar, Billy Lynn's Long
Halftime Walk, Money From Home, Dune, Dredd, Mission: Impossible - Fallout, Ghostbusters (2016, right eye first).
