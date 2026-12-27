# Killer Instinct on N64

The N64 port requires an 8 MiB Expansion Pak on console. The ROM includes
the game, music and movies. Builds use the original arcade files.

## Build and play

- **[KI Builder](../../README.md#build-an-n64-rom-with-ki-builder)** for macOS and Windows x64 opens the ROM folder automatically when the build finishes.
- **Manual builds** follow the [Windows](../../N64-Windows.md) or [Mac](../../N64.md) guide and write ROMs to `build/n64-game/`.

| Platform | ROM | Instructions |
| --- | --- | --- |
| Ares | `Killer-Instinct.z64` | Open the ROM in the emulator. |
| SummerCart64 | `Killer-Instinct.z64` | [Install on the SD card](cartridges.md#install-on-a-summercart64) |
| EverDrive 64 v2.5 | `Killer-Instinct-ED-v2.5.z64` | [Configure EEPROM saves](cartridges.md#save-on-an-everdrive-64-v25) |

**EverDrive 64 v2.5 owners must reset to the cartridge menu before powering
off** to preserve saves.

[Game settings and saves](settings.md) covers Practice controls, CPU
difficulty, visual options and leaderboards.

## Rendering and assets

- [Rendering architecture](renderer.md) covers all 17 stages, fighter sprites, effects and Tiny3D.
- [Optimizations](optimizations.md) explains the tradeoffs between speed, memory and image quality.
- [Game assets and cartridge media](media.md) covers animation data, movies, logos and announcer recordings.

## Development and testing

Start with [SDK setup](setup.md) and the [N64 build instructions](../../BUILD.md#n64).
Verify the ROM in Ares before testing on a console.

| Guide | Topics |
| --- | --- |
| [Ares testing](testing.md) | Emulator setup, gameplay checks, performance, ROM size and frame comparisons |
| [Hardware testing](hardware.md) | Console verification, capture and profiling |
| [Fight replays](replays.md) | Scripted matchups, finishers and full fights |
| [Diagnostics](diagnostics.md) | Build profiles, session hooks and EEPROM tests |
