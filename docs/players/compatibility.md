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
| Jellyfin Android TV 0.19.10 | ⚠️ DTS core or ❌ AAC transcode | ⚠️ DTS core |

The Karat results in the table are from RS8182.3811N, with Nova 6.4.3, Emby 3.5.63
(`com.mb.android`), and Kodi 21.3. The Cube’s Plex and Jellyfin results are from
PS7702. Kodi and Plezy handle DTS packing themselves. Wholphin used the system packer.
Plezy and Wholphin were tested on Gazelle PS7717 and Karat RS8182.

On RS8186.3977N, [wified reported](https://xdaforums.com/posts/90878057/) that
TrueHD, DTS-HD MA and DD+ worked in Kodi 22 and Plezy 2.26. In Plex 10.6,
TrueHD and DD+ Atmos worked, but DTS-HD MA played as DTS core and DD+ 5.1
without Atmos was silent.

For decoded audio, see the [PCM app table](../audio/native-rate-pcm.md#tested-apps).
