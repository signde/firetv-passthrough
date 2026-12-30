# Known limitations

- **FEL frame rate and seeking.** Playback, audio, and seeking have been checked at
  24 fps and at 25 fps over SMB on PS7717. 4K60 FEL can drop frames. Kodi may log
  recoverable warnings during seeks. On PS7711.5272N, one Cube rebooted when Kodi
  switched from P7 FEL to HDR10. The kernel logged video canvas warnings. The cause is unknown.
- **Unsupported FEL sample.** `DV FEL All Layers Test (Woman at 80s).mkv` (the rainbow
  pinwheel) uses different picture ordering and GOP structures in its base and enhancement
  layers. This violates [Dolby’s Profile 7 layer-alignment requirement](https://ott.dolby.com/OnDelKits/Dolby_Vision_Online_Delivery_Kit/v1/Documentation/Specs/Visio_Profiles/help_files/topics/c_notes_profile_public.html).
- **Audio transitions.** Invoking Alexa during TrueHD can trigger repeated microphone
  errors. Kodi can also have trouble switching from PCM to compressed output.
- **DTS-HD.** The tested source profile uses 48 kHz audio with 512-sample DTS core
  frames. Other source profiles and receiver hotplug during playback remain untested.
- **Peacock on Karat.** Live streams can intermittently freeze at startup. Reopen
  the stream, or reboot into Fire OS if playback stays frozen.
