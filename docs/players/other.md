# Third-party players

[Felzy](https://github.com/timstephens24/felzy/releases) supports FEL on the Cube. Check the player’s release notes for the features in your build.

The module does not maintain a player allowlist. Any compatible app can use the [FEL interface](../FEL-INTERFACE.md). Apps need separate support for [chroma positioning](../CHROMA-INTERFACE.md) and [menu and subtitle reporting](../DV-LEVELS-INTERFACE.md).

For audio, the player must send the original bitstream. Use **system passthrough** in Nova. See [results by app](compatibility.md) before comparing formats across players.
