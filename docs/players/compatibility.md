# Audio results by app

DTS output depends on the player and server. These are the results for the tested samples.

| App | Cube 3 / Gazelle | Stick 4K Max 2 / Karat |
| --- | --- | --- |
| Nova, system passthrough | ✅ DTS-HD MA, DTS:X | ✅ DTS-HD MA, DTS:X |
| Emby 3.5.63 | ✅ DTS-HD MA, DTS:X | ✅ DTS-HD MA, DTS:X |
| Kodi 21 | ✅ DTS-HD MA, DTS:X | ✅ DTS-HD MA, DTS:X |
| Plezy 2.22.0 | ✅ DTS-HD MA, DTS:X | ✅ DTS-HD MA, DTS:X |
| Wholphin 1.0.8 | ✅ DTS-HD MA, DTS:X | ✅ DTS-HD MA, DTS:X |
| Plex 2026.19.1 | ❌ AAC transcode | ✅ DTS-HD MA, DTS:X |
| Plex 2026.24.1 (Amazon Appstore) | Untested | ✅ [DTS-HD MA, DTS:X on RS8187.4055N](#plex-on-karat) |
| Jellyfin Android TV 0.19.10 | ⚠️ DTS core or ❌ AAC transcode | ⚠️ DTS core |

All Karat results except Plex 2026.24.1 are from RS8182.3811N. We tested Nova
6.4.3, Emby 3.5.63 (`com.mb.android`) and Kodi 21.3 on that build. On the Cube,
we tested Plex and Jellyfin on PS7702 and Plezy and Wholphin on PS7717.
Kodi and Plezy handle DTS packing themselves. Wholphin used the system packer.

For decoded audio, see the [PCM app table](../audio/native-rate-pcm.md#tested-apps).

## Plex on Karat

**Install Plex from the Amazon Appstore.** If you only get DTS core with a
sideloaded Android TV build, try the Appstore version before changing firmware.
[wified confirmed on XDA](https://xdaforums.com/posts/90886749/) that switching
to the Appstore version restored DTS-HD and DTS:X with **Settings → Player
Experience → Next Player** set to either **On** or **Off**.

We verified DTS-HD MA 5.1, DTS-HD MA 7.1 and DTS:X on a Denon AVR connected
through an LG G3 over eARC. We used Plex 2026.24.1, Fire TV AV v0.3.1 and
Fire OS 8.1.8.7 (RS8187.4055N). On the 7.1 sample, Plex handled IEC 61937
packing with **Next Player** on and Fire OS handled it with the setting off.
The receiver reported DTS-HD MA 7.1 in both cases.

On RS8186.3977N, [wified also reported](https://xdaforums.com/posts/90878057/)
that TrueHD, DTS-HD MA and DD+ worked in Kodi 22 and Plezy 2.26. Plex 10.6
played TrueHD and DD+ Atmos, but DD+ 5.1 without Atmos was silent.
The follow-up didn’t mention DD+ 5.1 on the Appstore version.
