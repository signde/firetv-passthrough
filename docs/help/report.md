# Report an issue

Include the following in your [GitHub issue](https://github.com/signde/firetv-passthrough/issues) or [XDA post](https://xdaforums.com/t/mod-magisk-root-fireos-7-8-fire-tv-av-audio-passthrough-dolby-vision-fel.4804107/).

- Device, exact Fire OS build, module version, companion version if installed, player and version.
- HDMI connections in order, including receiver, TV, soundbar or USB DAC model.
- Steps to reproduce, expected result, actual result and timestamp in the video. Mention which settings or alternative tracks change the outcome.
- MediaInfo for the file, selected audio track, receiver readout and server playback method. Include any transcoding reasons.
- [Module status and logs](index.md#check-module-status) captured while the problem is happening.

## Capture a playback log

From a terminal **on your computer**, run the command below before starting playback. Reproduce the issue, wait about 30 seconds, then press Ctrl+C.

```sh
adb logcat -v threadtime -T 1 > firetv-av.txt
```

Review the log before attaching it. Remove server addresses, access tokens, account details and private file paths. Keep the timestamps and error messages.
