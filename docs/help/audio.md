# Audio troubleshooting

## Receiver shows PCM or a different codec

1. Set Fire OS audio to **Best Available** and enable passthrough in the player.
2. Check the selected audio track and the server’s playback details. An audio transcode can change the format even when the video plays directly.
3. Compare [tested apps](../players/compatibility.md) and check [DTS-HD requirements](../audio/passthrough.md#dts-hd-and-51-speakers).
4. Check [module status](index.md#check-module-status) during playback.

## Music plays at the wrong rate

Check the [app table](../audio/native-rate-pcm.md#tested-apps). Some players resample before sending audio to Fire OS. If the issue appears after switching players, try [Release when needed](../audio/handoff.md). For a USB DAC, check [startup and connection tips](../audio/usb-dac.md#playback-and-connection-tips).

## The next app is silent and video stutters

On Cube 3, a player could leave the high-resolution PCM output stuck even after you closed it. In [one reported case](https://github.com/signde/firetv-passthrough/issues/22), YouTube then played a 25 fps clip at about 8 fps with no sound.

Fire TV AV v0.3.0 fixes a hang when the first block of audio is too small for Fire OS to start playback. The main module applies the fix automatically on compatible audio drivers. You can leave **Native-rate PCM** off.

If this still happens, note which app played first, which app lost sound and whether it also happens in reverse order. [Capture a log](report.md#capture-a-playback-log) before rebooting the Cube.

## Mixer recovery

When a high-resolution or multichannel stream closed while the Android mixer
was still playing, Fire OS could free a buffer the mixer still needed. System
sounds and other mixer audio could then stop until the audio service restarted.
Fire TV AV keeps the buffer until the mixer can release it on its next write.
This fix applies even with native-rate PCM off.

The same renderer could also wait forever once a track had run dry a few times, for
example when an app was late with its audio: each time, the last write is shorter than
a full buffer, and the renderer lost count. The high-resolution output then stayed
taken until the audio service restarted. Fire TV AV makes the renderer count such
writes in full.

Fire TV AV restores the previous value of `highresaudio.enable` when the audio
runtime stops and retries a failed restore before reconnecting. If Fire OS
restarts the audio service, an existing track can stay at 48 kHz after the
module reconnects. Stop and reopen playback to restore the source rate.

[Mixer test results](../reference/pcm-tests.md#mixer-recovery-tests)
