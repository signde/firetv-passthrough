# ADB configuration

Use the app for routine changes. Run the `adb` commands below on your computer. Choose only the command for the setting you want. The companion has its own configuration file.

## Hide AC-4 decoder

To set it directly from your computer, run **one** of these ADB commands,
then run `adb reboot` to apply the change.

```sh
# Hide the AC-4 decoder
adb shell "su -c 'sed -i s/^HIDE_AC4_DECODER=0/HIDE_AC4_DECODER=1/ /data/adb/modules/firetv_passthrough/config.sh'"

# Restore the AC-4 decoder (default)
adb shell "su -c 'sed -i s/^HIDE_AC4_DECODER=1/HIDE_AC4_DECODER=0/ /data/adb/modules/firetv_passthrough/config.sh'"
```

## Native-rate PCM

To change the setting from a computer, run one of these commands followed by
`adb reboot`.

```sh
# Turn on native-rate PCM
adb shell "su -c 'sed -i s/^ENABLE_NATIVE_RATE_PCM=0/ENABLE_NATIVE_RATE_PCM=1/ /data/adb/modules/firetv_passthrough/config.sh'"

# Turn off native-rate PCM (default)
adb shell "su -c 'sed -i s/^ENABLE_NATIVE_RATE_PCM=1/ENABLE_NATIVE_RATE_PCM=0/ /data/adb/modules/firetv_passthrough/config.sh'"
```

## Release when needed

You can also run one of these commands and reboot.

```sh
# A paused app gives up the high-resolution output when another app wants it
adb shell "su -c 'sed -i s/^HIRES_HANDOFF=0/HIRES_HANDOFF=1/ /data/adb/modules/firetv_native_pcm/config.sh'"

# A paused app keeps the output (default)
adb shell "su -c 'sed -i s/^HIRES_HANDOFF=1/HIRES_HANDOFF=0/ /data/adb/modules/firetv_native_pcm/config.sh'"
```

## Direct USB DAC output

!!! danger "Line output is full volume"
    Read the [USB volume precautions](../audio/usb-dac.md) first. Never use line output with headphones.

From a computer, run one of these and reboot. They take care of the volume too, which a
change in `config.sh` by hand doesn't do before the reboot:

```sh
# Turn on direct USB DAC output (native-rate PCM must be on too), or off (default)
adb shell "su -c 'sh /data/adb/modules/firetv_passthrough/scripts/usb-direct.sh on'"
adb shell "su -c 'sh /data/adb/modules/firetv_passthrough/scripts/usb-direct.sh off'"

# Line output: always at full level, not for headphones
adb shell "su -c 'sh /data/adb/modules/firetv_passthrough/scripts/usb-direct.sh line'"

# Volume control with the remote (default). Starts low
adb shell "su -c 'sh /data/adb/modules/firetv_passthrough/scripts/usb-direct.sh volume'"
```

## HDMI input at 48 kHz

Run one of these commands, then `adb reboot`.

```sh
# The HDMI input always runs at 48 kHz
adb shell "su -c 'sed -i s/^ENABLE_HDMI_INPUT_48K=0/ENABLE_HDMI_INPUT_48K=1/ /data/adb/modules/firetv_passthrough/config.sh'"

# Fire OS chooses the rate (default)
adb shell "su -c 'sed -i s/^ENABLE_HDMI_INPUT_48K=1/ENABLE_HDMI_INPUT_48K=0/ /data/adb/modules/firetv_passthrough/config.sh'"
```

## Mono movie tracks

Restart the player after changing the setting.

```sh
# Mono movie tracks on the center channel
adb shell "su -c 'sed -i s/^MONO_MOVIE_CENTER=0/MONO_MOVIE_CENTER=1/ /data/adb/modules/firetv_native_pcm/config.sh'"

# Mono movie tracks left and right (default)
adb shell "su -c 'sed -i s/^MONO_MOVIE_CENTER=1/MONO_MOVIE_CENTER=0/ /data/adb/modules/firetv_native_pcm/config.sh'"
```

## Temporary noise filter tests

On the Cube, run one pair at a time from a root shell while a video plays.
The driver can reset these controls at the next playback start. The main switch
also changes individual noise filter bits, so restart playback after testing to
restore your selected filters.

```sh
nr=/sys/devices/platform/multi-di/deinterlace/di0/nr_debug
# Turn off the combined noise reduction stage, then turn it back on.
echo disable > "$nr"
echo enable > "$nr"

# Compare half the picture, then stop the demo.
echo "demo enable" > "$nr"
echo "demo disable" > "$nr"
```
