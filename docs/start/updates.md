# Updates and removal

## Update on Cube 3

For a first install or an upgrade from a version older than **v0.2.10**,
[install the latest release through Magisk](install.md).

If your Cube 3 already runs **v0.2.10 or later**, you can update from the app.

!!! note "Companion status changed"
    If you have the native PCM companion enabled in Magisk and are upgrading
    from **v0.2.11 or v0.3.0**, [install both ZIPs manually](#manual-update-on-either-device)
    before rebooting. The bug is in the updater on those versions. Once you
    have v0.3.1 or later, you can use the app again. If the companion is
    disabled or absent, you can use the app now.

1. Open **Fire TV AV → Updates → Check for updates**. The check includes
   signed GitHub prereleases. Select **What’s new** to read the release notes.
2. If an update is available, select **Install and restart** and confirm.
   Leave the Cube powered on. Fire TV AV verifies the downloads and checks
   your firmware before asking Magisk to install the update.
3. After the Cube restarts, open **Fire TV AV → Updates** to confirm the new version.

If the native PCM companion is installed and enabled, the app updates it
along with the main module. Your settings and Zygisk configuration stay the same.

**Check when Fire TV AV opens** is off by default. If enabled, it checks
only when you open the app. You still confirm each installation.

Finish other pending Magisk updates first. If the updater reports a problem
with pending modules, check them in Magisk before restarting. Keep ADB access
available for recovery. The updater cannot repair a Cube that won't boot.
Manual installation still works on both devices. Use Magisk on Stick 4K Max 2.

## Manual update on either device

Download the new main ZIP from [Releases](https://github.com/signde/firetv-passthrough/releases). Install it over the current version in Magisk. If you use the PCM companion, install the matching companion ZIP from the same release before rebooting. Your settings carry over.

## Uninstall

Disable or remove Fire TV AV and the optional companion in Magisk, then reboot.

## Before a Fire OS update

Disable both modules first. Check the new build against the [firmware table](firmware.md) before enabling them again.
