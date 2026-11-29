# Sense Star Stuff Toggle Off

A Starfield Script Extender (SFSE) plugin that lets the configured Power control cancel an active Sense Star Stuff cast.

## Behavior

Cast Sense Star Stuff with your configured Power control. Press that control again while the effect is active to request cancellation. When the engine accepts cancellation, the plugin plays the game's existing release sound once and requests prompt cleanup of player-owned Sense Star Stuff highlights. Native engine cleanup remains authoritative. Gameplay validation confirmed the expected cue and prompt whole-roster disappearance; rendered timing was observed qualitatively, not frame-measured.

## Requirements

- Starfield for Windows, runtime 1.16.244.0 (x64).
- SFSE 0.2.21 for that runtime, installed separately.
- Launch the game through SFSE.

## Installation

Download `SenseStarStuffToggleOff.7z`. Its `SFSE` directory contains the plugin. Install or deploy its contents into the game's `Data` directory with your mod manager, or copy the `SFSE` directory into `Data` for a manual installation.

## Validation and limitations

The production build passed user-led checks for ordinary controller activation and cancellation, rapid and repeated cancellation, below-cost cancellation, the default keyboard Power control, ordinary Void Form activation, and a ten-cycle Wand-active check. The expected sound and prompt whole-roster visual cleanup were observed; no crash was reported. These are qualitative observations.

MO2 compatibility, actual remapped-input combinations, and broader coverage across unrelated powers have not been established. Do not infer a numerical rendered-latency guarantee from the gameplay observations.

## Build

See [Building](docs/BUILDING.md) for the Visual Studio solution, test projects, and SFSE header prerequisite.

## Development disclosure

This project was developed with AI assistance under human project direction and review. Gameplay validation was performed by the human tester.

## License

The original project code is distributed under the MIT License to the extent the project owner holds the applicable rights. See [LICENSE.txt](LICENSE.txt) and the [SFSE PluginAPI.h notice](SFSE-PluginAPI-Notice.txt).

