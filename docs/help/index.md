# Installation and recovery

If the installer rejects a build, compare the full build number with [supported firmware](../start/firmware.md). Check the Magisk installation log. The module verifies the installed files as well as the device model.

If you need to roll back, [disable both modules](../start/updates.md#uninstall) in Magisk and reboot. If the Cube fails to start after enabling VC-1, see [VC-1 recovery](../video/vc1.md#recovery).

## Module payload checksum mismatch

Starting with v0.3.0, both Magisk installers check the packaged defaults, the list of file checksums and the files themselves before restoring saved settings. If a file is missing or fails verification, installation stops before the main module loads its firmware checks.

If Magisk reports `Module payload checksum mismatch`, download a fresh, unmodified ZIP from [Releases](https://github.com/signde/firetv-passthrough/releases). Check available storage and retry. If it happens again, include the ZIP filename and Magisk install log in your [report](report.md).

## Check module status

Run these commands from a root shell after the module has finished starting.

```sh
aparam get 0 hdmi_format
cat /data/adb/modules/firetv_passthrough/status.txt
tail -40 /data/adb/modules/firetv_passthrough/dolby.log
tail -40 /data/adb/modules/firetv_passthrough/dts.log
```

Expect `hdmi_format=6` for HDMI bypass and `ACTIVE` for the DTS component.
While the HDMI input plays through a USB DAC, `hdmi_format` can show an earlier
value. Bypass then takes effect when you leave the input.
On a Cube configured for FEL, the following command should return a status starting with `READY`.

```sh
cat /data/adb/modules/firetv_passthrough/video/fel-status.txt
```

If playback fails, stop and reopen the stream. Repeated audio-service failures
stop further DTS attachment. Check the logs before retrying and run only one set
of audio hooks at a time.

[Audio](audio.md) · [Video](video.md) · [Known limitations](limitations.md) · [Report an issue](report.md)
