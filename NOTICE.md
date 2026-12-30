# Third-party notices and provenance

The MIT license applies to original project source and documentation. It does
not replace the licenses of Frida or any firmware components.

## Native-rate PCM

[en6ads](https://github.com/en6ads) contributed the [Cube 3 mixer fix, native-rate PCM support and optional Zygisk companion](https://github.com/signde/firetv-passthrough/pull/7), along with the [Fire TV AV app controls](https://github.com/signde/firetv-passthrough/pull/8).

## Developer Tools audio overlay

The overlay bundles [frida-java-bridge 7.0.13](https://www.npmjs.com/package/frida-java-bridge/v/7.0.13)
under LGPL-2.0 WITH WxWindows-exception-3.1. The lockfile in `src/overlay`
pins the source package and its integrity hash. See `tools/build-overlay.sh`
to rebuild with a modified bridge. Licenses for buffer, base64-js and ieee754
are in `licenses/third-party/ssm-audio/`.

## Frida 17.22.2

The build packages the official `frida-inject-17.22.2-android-arm` executable.
It is not committed to this repository. The module ZIP includes component notices
under licenses/. Distributions of the module ZIP must include the pinned source companion:
`frida-17.22.2-source-and-notices.tar.gz`.

See [the dependency inventory](third_party/frida/README.md),
[source manifest](third_party/frida/source-manifest.json), and
[rebuild/relink instructions](third_party/frida/BUILDING.md).
Those materials cover the additional LGPL and permissively licensed components;
Frida's top-level wxWindows exception does not override their individual terms.

Upstream: https://github.com/frida/frida/tree/17.22.2

- Compressed SHA256: cb9621771f5922272ef64c51259b904027cb026d756864716fc98455f338d356
- Executable SHA256: 6a6d539f09cc2ed2679b8bdea3ce2cb343224adc6887d9fb227b5d1f41bebf07

## Firmware and research

No Amazon vendor libraries or captured media are distributed in this repository.
Karat installation generates an overlay from the device's own `aparam` utility.
It removes one unused DT_NEEDED dependency on libmediaplayerservice.so and
requires the tested input/output hashes. Neither the stock nor corrected utility
is included in the repository or module ZIP.

Firmware paths, hashes and offsets identify the verified integration points.
The native packer and lifecycle hooks are supplied in src/. Playback comparisons
used Kodi's working IEC output as a reference. Related implementation context:

- Kodi: https://github.com/xbmc/xbmc
- Plezy DTS work: https://github.com/edde746/plezy/commit/658469f9545398ab56835315796045716c6bc57f
- Magisk module format: https://topjohnwu.github.io/Magisk/guides.html

Amazon, Dolby, DTS, Kodi, Emby, Nova, Frida and Magisk names identify compatibility
or third-party components. This project is not endorsed by those projects or owners.

## Project provenance

Combines the original project code from
[Fire TV Dolby passthrough v0.3.2](https://github.com/signde/firetv-dolby-passthrough/tree/v0.3.2)
and [Fire TV DTS-HD passthrough v0.2.0](https://github.com/signde/firetv-dtshd-passthrough/tree/v0.2.0).

## FEL components

The FEL kernel helpers derive from [djnice's Android VLC FEL work](https://github.com/djnice/vlc-fel-android)
and retain GPL-2.0-or-later licensing. Their complete corresponding helper sources
are under src/fel. They build against Amazon's matching Gazelle Linux 5.4.125
source, configuration and symbol versions. No stock kernel image or proprietary
Dolby binary is bundled.

## HDCP helper module

The kernel module `hdcp-guard/src/hdcp_guard.c` is licensed under GPL-2.0-only. It ships only in the separate
module built from `hdcp-guard/`, together with its source and the license text.

## Cube 3 audio and video controls

Thanks to [en6ads](https://xdaforums.com/posts/90854014/) for identifying and testing the picture filter controls.

The Cube 3 Dolby IEC position tracker and Android HAL interface declarations
are adapted from Broken Light (Javs), [Tesseract VP audio, commit 25ea3a5](https://github.com/Javbomb/tesseract-vp/tree/25ea3a5c86031859611860ee2b25558473252204/audio).
See [the MIT license](licenses/tesseract-iec-position-MIT.txt).

The optional Cube 3 remote-prompt control uses the Fire OS property identified by Javs in [Tesseract VP](https://www.avsforum.com/posts/65052569/). Fire TV AV implements the switch independently.
