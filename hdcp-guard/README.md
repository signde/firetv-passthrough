# Local video when HDCP fails (Cube 3)

An **experimental** Magisk module of its own, separate from Fire TV AV. It works with or without Fire TV AV.

When HDCP fails, Fire OS blanks the picture and mutes the sound after a few seconds, even
for your own unprotected files. This module keeps both on for unprotected playback in
**Kodi FEL** and **Wholphin FEL**. It needs a Fire TV Cube 3 with **PS7718.5826N**.

It is meant for development and testing: with an HDMI capture device attached, HDCP can fail, and
the picture is then gone before you can check frame pacing, audio sync or Dolby Vision.

It is community-supported: the maintainer does not test it or troubleshoot it.
**Use at your own risk.**

## What it does and does not do

HDCP itself stays on: Fire OS still uses it wherever it works. The module overrides one thing, Fire OS's
blanking after HDCP has failed. **The HDMI output is then unencrypted**, so it does this only while

- one of those two players is alone in front, with nothing in picture-in-picture
- no secure (protected) video decoding or secure output is active, or was in the last five seconds
- the player holds no Android DRM session, and no other installed app that holds one is playing sound.
  Fire OS's own system processes are not checked for that sound.

Everything else stays blanked when HDCP fails: the home screen, streaming apps and protected
video in the two players. The exceptions are under [Limits](#limits). If the helper's script or kernel module stops, Fire OS's blanking returns.

## Install, switch off, update, remove

Installing it is the opt-in: there is no other switch, and nothing about it in the Fire TV AV app.

- **Install:** install `firetv-hdcp-guard-v*.zip` in Magisk and reboot. The installer refuses any other
  device or Fire OS version. The module checks again at every start, so it stays off after a system update.
- **Disable:** turn the module off in Magisk. It takes effect within a few seconds, without a reboot. After
  Dolby Vision output, unloading can wait until the Cube has been to sleep and woken. Nothing is
  let through meanwhile. Once it has stopped, nothing of it runs or starts at boot.
- **Enable again:** turn it on in Magisk, then press the module's **Action** button or reboot.
  Turning it on alone does not start it, unless it had not finished stopping.
- **Update:** install the new ZIP over it and reboot. The old version keeps running until then. Magisk
  also switches a disabled module back on when you install over it. The Fire TV AV app does not update this module.
- **Remove:** remove it in Magisk. It stops like when you disable it, and Magisk deletes its files at the next
  boot. It stores nothing permanent elsewhere and changes no saved Fire OS setting. If an update was still waiting
  for a reboot, Magisk installs that instead: remove the module again after the reboot.
- **After a crash:** if the Cube restarts within the first minute or two after the helper loads, the helper stays
  off. A normal reboot in that time counts too. Pressing **Action** loads it again, so read the log first.

**Action** also shows whether the helper is running. The log is `hdcp-guard.log` in
`/data/adb/modules/firetv_hdcp_guard`.

## Limits

- The picture can show briefly when you open the player, then goes black. Picture and sound come
  back for good after about 5 seconds. Opening the player also makes Android's HDMI sound output
  reappear. Apps such as Netflix that keep running in the background then check Android DRM, and
  each check blanks for 5 seconds. In tests it took up to about 17 seconds with Netflix running.
  The same can happen after waking the Cube.
- On displays where HDCP works, Fire OS turns HDCP off for a moment during a mode change. A frame
  from an allowed, unprotected player can be let through then.
- The screensaver stays blanked, also over one of the two players.
- After you leave the player, another app that is **not** playing protected video can be
  visible and heard for about 2.5 seconds. So can an app that already has Android DRM open and
  decrypts its video in software.
- System messages drawn over the player are shown too. Sound from other apps that do not use
  Android DRM can be heard while the player is in front.
- Do not play protected streams through Kodi add-ons while the module is on. It looks for
  Android's DRM and secure decoding, and cannot recognize an add-on that decrypts by itself.
- If another app that already has Android DRM open starts protected sound in the background,
  it can be heard for about 2.5 seconds.
- Fire OS's own system processes are not checked for protected sound, because one of them,
  Android's service manager, is always connected to the DRM service. Amazon's cast receiver is also a system
  process, so sound from protected casting in the background might be heard for as long as the player is in front. Casting was not tested.

## Build

`build-kernel.sh` builds `hdcp_guard.ko`. It needs the Docker image and the prepared PS7718 kernel from
[BUILDING.md](https://github.com/signde/firetv-passthrough/blob/main/BUILDING.md). `build-hdmi-audio.sh` rebuilds `hdmi-audio.dex`, only needed after a change to
`src/HdmiAudio.java`. Then, from the repository root:

```sh
python3 hdcp-guard/package.py    # writes dist/firetv-hdcp-guard-v*.zip
python3 tests/hdcp-guard.py
```

The kernel module is GPL-2.0-only (`GPL-2.0.txt` in the ZIP). The rest is MIT, like Fire TV AV.
