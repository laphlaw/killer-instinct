# Killer Instinct port

A native port of the arcade game Killer Instinct (version 1.5d) to macOS,
Linux, Windows and the Nintendo 64. The game logic is recovered from the
arcade program and runs as portable C. Each platform adds its own drawing,
audio and input.

<p>
  <img src="docs/images/character-select.png" width="320" alt="Character select">
  <img src="docs/images/fight-castle.png" width="320" alt="Jago and Glacius on the Castle stage">
  <img src="docs/images/fight-canyon.png" width="320" alt="Thunder and Riptor on the Canyon stage">
</p>

Screenshots from the macOS build.

## Quick start

**Playing on Nintendo 64?** Choose your computer to build a ROM for
SummerCart64 or EverDrive 64 v2.5.

- [Windows 11 with WSL](N64-Windows.md)
- [Mac with Apple silicon or Intel](N64.md)

For desktop builds, start with [your arcade files](BUILD.md#make-the-assets).

### Developer checks

Install the [tools for your platform](CONTRIBUTING.md#set-up), then run the
unit tests from the repository root.

```sh
gmake test-unit
```

Use `make` for these checks if that is the name of GNU Make on your system. Install the pinned formatters before checking formatting.

```sh
python3 -m venv build/format-tools
build/format-tools/bin/pip install -r tools/dev/requirements-format.txt
PATH="$PWD/build/format-tools/bin:$PATH" gmake check-format
```

Unit tests and formatting checks run without game assets. You can also
[check that Linux, Windows and N64 builds compile](docs/testing.md#compile-without-the-assets)
using placeholder headers.

## You need your own arcade ROM

To build a playable game, supply the Killer Instinct v1.5d arcade files as
MAME's `kinst` set. The set includes the boot ROM `ki-l15d.u98`, eight sound
ROMs and the disk image `kinst.chd` or `kinst.raw`.
[Build instructions](BUILD.md#make-the-assets) cover asset setup and the
prerequisites for each target.

| Platform | Build target | Output |
| --- | --- | --- |
| macOS | `macos` | `build/macos/Killer-Instinct.app` |
| Linux | `linux` | `build/linux/killer-instinct` |
| Windows x86-64 | `windows` (MinGW-w64 cross-build) | `build/windows/Killer-Instinct/Killer Instinct.exe` |
| Nintendo 64 | `n64` | `build/n64-game/Killer-Instinct.z64` |

The N64 ROM includes the movies and requires an 8 MiB Expansion Pak. Desktop
builds offer optional [music and announcer packs](docs/content-packs.md) and
[Killer Instinct 2 stages](BUILD.md#optional-killer-instinct-2-stages).

## Eyedol's Ultra

During a combo with the opponent low on their second life bar, hold Back for
about a third of a second, then press Forward and Medium Punch together for
an 18-hit Ultra. Heavy Punch still gives the Golf Swing ender. A stored
Combo Breaker charge adds afterimages during the Ultra.

To try it in Practice, set the dummy to **Ultra Ready** and stand close.
Land Hard Kick, press Medium Punch, and hold Back during the automatic hits.
Finish the input as the low club swing connects for a 22-hit combo.

## Practice Combo Challenges

In the Practice pause menu, choose **Combo Challenges** to watch or try ten
Ultra routes. While watching, use Up to pause or resume, Left and Right to
step while paused, and Down to restart. Press Enter or A to try the route
with an input guide. Landing the target Ultra saves a completion mark.

| Action | Desktop | N64 |
| --- | --- | --- |
| Reset the attempt | Enter | Tap Z |
| Return to the catalog | Esc | Start during an attempt, B while watching |

Leaving the catalog restores the Practice fight you entered from.

## Documentation

| Read | For |
| --- | --- |
| [Build instructions](BUILD.md) | Asset setup and platform builds |
| [Contributing](CONTRIBUTING.md) | Development setup and pull requests |
| [Code layout](docs/code-layout.md) | Where to find simulation, combat, rendering and audio code |
| [Glossary](docs/glossary.md) | Arcade terms and game state |
| [Testing](docs/testing.md) | Which checks to run and what they require |
| [Nintendo 64 guide](platform/n64/README.md) | SDK setup, Ares and console testing |

## License

The project's own code is released under the [MIT License](LICENSE). The
license covers only the original code in this repository. It does not cover
Killer Instinct game data, which you must supply yourself, or third-party code,
which keeps its own license. See
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Killer Instinct is a trademark of its owners. This project is not affiliated
with or endorsed by them.
