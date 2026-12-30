# Fire TV Cube (3rd gen) frequently asked questions

**Note: As of December 22, 2026, the latest firmware available OTA from Amazon (PS7719)
has been patched and is no longer rootable.**

## Can I buy a new device if I want to unlock it?

Yes, and that will be the case for some time. Amazon manufactures this device in batches.
As of December 2026, the newest reported batch is shipping with PS7711, meaning any Cube
you can currently purchase new should be rootable.

During initial setup, a new device will try to apply a one-time forced update to the latest firmware.
You can bypass this, however, by using one of several techniques noted [here](https://xdaforums.com/t/unlock-magisk-twrp-firetv-3nd-gen-cube-gazelle-ps7718.4800530/post-90725057).

Once the device is unlocked, it will stay that way because the unlock process disables OTA updates.

## Will unlocking my device prevent future updates?

The unlock process disables OTA updates. Using TWRP, you can flash newer firmware as documented
[here](https://xdaforums.com/t/unlock-magisk-twrp-firetv-3nd-gen-cube-gazelle-ps7718.4800530/post-90725059).

## What is the best firmware version for Fire TV AV?

Amazon does not publish change logs for firmware updates, so it's hard to know everything that has changed.
There is no consensus on the best firmware version. Once the device is unlocked, most of the egregious restrictions Amazon has
applied in newer versions can be reversed. I use PS7718 and have not observed any major issues.

## Why use this device when it only has 100 Mbps Ethernet?

If you prefer a wired connection and high-bitrate remuxes over 100 Mbps are a concern,
a USB Ethernet adapter can be used to achieve ~350 Mbps, which is over double what the current Ultra HD Blu-ray spec allows.
USB adapters from popular brands using either the ASIX AX88179A or the Realtek RTL8153 chipset are known to work in both
Fire OS and CoreELEC.

## Do I need Zygisk for movies?

No. The main module handles bitstream passthrough and FEL. The [companion](../audio/companion.md) adds options for decoded PCM.

## Do I need eight speakers for DTS-HD?

No. The [eight-channel requirement](../audio/passthrough.md#dts-hd-and-51-speakers) refers to the capabilities advertised over HDMI.
