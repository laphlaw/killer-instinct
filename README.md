# Killer Instinct port

A native port of the arcade game Killer Instinct for macOS, Linux, Windows and... yes, the Nintendo Ultra 64.

To build a playable game, you need your own Killer Instinct v1.5d arcade files (MAME's `kinst` set).

## Quick start

- **Nintendo 64:** Use the **[KI Builder UI](tools/ki-builder/README.md)** to compile an N64 ROM on macOS or Windows (on Linux or CLI, use [Docker](DOCKER.md)).
- **Desktop (macOS, Linux, Windows):** Build natively with [BUILD.md](BUILD.md). Support for desktop ports in the KI Builder UI is coming later.

## Guides

### Building and playing

| Guide | Covers |
| --- | --- |
| [Build instructions](BUILD.md) | Asset setup and native builds for macOS, Linux, Windows and N64 |
| [KI Builder](tools/ki-builder/README.md) | Desktop app for building an N64 ROM on macOS and Windows x64 |
| [Docker build guide](DOCKER.md) | Command-line Docker builds for macOS, Windows and Linux |
| [N64 on Mac](N64.md) · [N64 on Windows](N64-Windows.md) | Native N64 build guides without Docker |
| [Nintendo 64 guide](platform/n64/README.md) | Cartridges, save backups, settings, rendering, SDK setup and testing |
| [Content packs](docs/content-packs.md) | Optional soundtrack, KI (2013) announcer and KI2 stages |

### Development

| Guide | Covers |
| --- | --- |
| [Contributing](CONTRIBUTING.md) | Environment setup, unit tests, formatting and pull requests |
| [Code layout](docs/code-layout.md) | Where to find simulation, combat, rendering and audio code |
| [Glossary](docs/glossary.md) | Arcade terms and game state |
| [Testing](docs/testing.md) | Test levels, commands and requirements |
| [Releasing](RELEASING.md) | Local release verification, tagging and publishing |

## License

The project's own code is released under the [MIT License](LICENSE). The
license covers only the original code in this repository. It does not cover
Killer Instinct game data, which you must supply yourself, or third-party code,
which keeps its own license. See
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Killer Instinct is a trademark of its owners. This project is not affiliated
with or endorsed by them.
