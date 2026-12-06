# Sense Star Stuff Toggle Off

A Starfield Script Extender (SFSE) plugin that lets the configured Power control cancel an active Sense Star Stuff cast.

## Behavior

Cast Sense Star Stuff to locate enemies. After combat, press your configured **Power** control again to clear remaining highlights from supported NPCs, especially followers. When the engine accepts cancellation, the plugin plays the existing release sound once. Native engine cleanup remains authoritative.

**Known limitation:** Dynamically generated crowd NPCs can remain highlighted after cancellation. Later instrumented gameplay trials observed this in New Atlantis and Neon.

## Requirements

- Starfield for Windows, runtime 1.16.244.0 (x64).
- SFSE 0.2.21 for that runtime, installed separately.
- Launch the game through SFSE.

## Installation

Download `SenseStarStuffToggleOff.7z`. Its `SFSE` directory contains the plugin. Install or deploy its contents into the game's `Data` directory with your mod manager, or copy the `SFSE` directory into `Data` for a manual installation.

## Validation and limitations

The production build passed user-led checks for ordinary controller activation and cancellation, rapid and repeated cancellation, below-cost cancellation, the default keyboard Power control, ordinary Void Form activation, and a ten-cycle Wand-active check. Henry reported the expected cue and prompt disappearance of the highlights observed during the production checks. In a separate controlled diagnostic trial, Andreja and the other visible recipients cleared. These observations were qualitative, and no crash was reported during the production checks. See the [validation record](docs/VALIDATION.md) for evidence boundaries.

MO2 compatibility, actual remapped-input combinations, and broader coverage across unrelated powers have not been established. Do not infer a numerical rendered-latency guarantee from the gameplay observations.

## Build

See [Building](docs/BUILDING.md) for the Visual Studio solution, test projects, and SFSE header prerequisite.

## Development disclosure

This project was developed with AI assistance under human project direction and review. Gameplay validation was performed by the human tester.

## License

This release is provided under the [Sense Star Stuff Toggle Off Source-Available Noncommercial License](LICENSE.txt). It allows personal noncommercial use, source inspection and noncommercial source sharing, private compilation and testing. Redistribution of compiled plugins or mod packages requires the Project Owner's prior written permission. Ordinary gameplay videos, reviews, tutorials, streams and commentary, including monetized content, are allowed under the license.

The original v1.0.0 MIT distribution remains governed by its MIT grant. This revision does not revoke or narrow rights already granted for that distribution, including for identical material. The original source commit was `3ffc43b9c34c5e8045e676eae9cdf61b2d394963`; the original archive SHA-256 was `A01DE415C8FA8FABCC8846EF78A5DD06D29E3441973ABEBF531426D88F58E2F1`. See [Licensing history](docs/LICENSING.md).

The separate SFSE `PluginAPI.h` MIT notice is included as [SFSE-PluginAPI-Notice.txt](SFSE-PluginAPI-Notice.txt) and remains unchanged.
