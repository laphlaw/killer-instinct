# Killer Instinct port

A native port of the arcade game Killer Instinct for macOS, Linux, Windows and... yes, the Nintendo Ultra 64.

## Quick start

You'll need your own Killer Instinct v1.5d arcade files. Put `kinst.zip` and
`kinst.chd` (or `kinst.raw`) together in one folder.

### Build a Nintendo 64 ROM

**Prefer an app?** [Download KI Builder Beta 6](tools/ki-builder/README.md#download)
for macOS or Windows x64. This release requires Docker. To use the app without
Docker, [run it from source](tools/ki-builder/README.md#run-from-source).

**Prefer the command line?** Follow the [first-time setup](docs/native-builder.md#requirements),
then run one command from your Git clone. Replace the example path with your folder.

**macOS or Linux** (Mac requires Apple's Command Line Tools and Homebrew)

```sh
./ki-build --assets "/path/to/KI Assets"
```

**Windows x64 (PowerShell)**

```powershell
.\ki-build.cmd --assets "C:\KI Assets"
```

The first run sets up the tools. You'll find `Killer-Instinct.z64` in
`build/native/` for SummerCart64 or Ares. Add `--target everdrive` for
EverDrive 64 v2.5. Builds run natively by default. Add `--method docker`
to use Docker.

[Build options](docs/native-builder.md#options) · [Play on N64](platform/n64/README.md#build-and-play)

### Play on a computer

Start with [desktop asset setup](BUILD.md#make-the-assets), then build for [macOS](BUILD.md#macos),
[Linux](BUILD.md#linux) or [Windows](BUILD.md#windows).

## Guides

### Building

| Guide | Covers |
| --- | --- |
| [Build instructions](BUILD.md) | Asset setup and native builds for macOS, Linux, Windows and N64 |
| [KI Builder](tools/ki-builder/README.md) | N64 app, arcade files, cartridge selection and troubleshooting |
| [KI Builder CLI](docs/native-builder.md) | System requirements, options and offline builds |
| [Docker Compose](DOCKER.md) | Build directly with Compose |
| [N64 on Mac](N64.md) · [N64 on Windows](N64-Windows.md) | First-time setup and manual developer builds |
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
