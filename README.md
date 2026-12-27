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

### Build an N64 ROM with Docker

Use the same steps on **Windows, Mac or Linux**. You need your own Killer
Instinct v1.5d arcade files and an Expansion Pak to play on a console.

1. [Install Docker](https://docs.docker.com/get-started/get-docker/) and start it.
   Use Docker Desktop on Windows or Mac, or Docker Engine with the Compose
   plugin on Linux. Use Linux containers. We recommend giving Docker
   8 GB of memory and 20 GB of free disk space for the first build.
2. [Download the source ZIP](https://github.com/laphlaw/killer-instinct/archive/refs/heads/main.zip)
   and extract it. Open the folder containing `compose.yaml`.
3. Create a folder called `roms` there. Put **`kinst.zip`** (boot and sound
   ROMs) and **`kinst.chd`** (or `kinst.raw`) inside. Leave `kinst.zip` zipped.
   Optionally, put either or both KI (2013) announcer recordings in
   `sources/ki2013/` and music in `sources/soundtrack/`. See
   [optional audio](#optional-audio) below.
4. Open a terminal in the folder containing `compose.yaml`. On Windows,
   right-click in the folder and choose **Open in Terminal**. On Mac,
   right-click the folder in Finder and choose **New Terminal at Folder**
   under **Services**.
5. Run **one** command below. Wait for **Ready** before copying the ROM.
   If Docker says `output clipped`, keep waiting. Missing optional music
   and voice packs are fine.

On a six-core ARM64 Linux VM, the tools took about 12 minutes to build
and the game took about 4 minutes. Docker caches the tools for next time.

**SummerCart64**

```sh
docker compose run --rm --build summercart
```

Copy `output/Killer-Instinct.z64` to the top level of your
[SummerCart SD card](platform/n64/README.md#install-on-a-summercart64).

**EverDrive 64 v2.5**

```sh
docker compose run --rm --build everdrive
```

Copy `output/Killer-Instinct-ED-v2.5.z64` to your SD card. Add `Q7=2` on
its own line in `ED64/save_db.txt` once. **Reset to the EverDrive menu
before powering off** to [keep your saves](platform/n64/README.md#save-on-an-everdrive-64-v25).

Docker downloads the tools first, then builds the game offline with
read-only access to `roms/` and `sources/`. The movies are inside the ROM. If a build
fails, fix the reported problem and run the same command again.

Prefer to build without Docker? See [Windows with WSL](N64-Windows.md)
or [Mac](N64.md). For desktop builds, start with
[your arcade files](BUILD.md#make-the-assets).

### Optional audio

Docker includes all the audio tools. Docker and native setup search the same
folders, including subfolders and ZIP archives. Keep your filenames and use
the usual build command.

```text
roms/
  kinst.zip
  kinst.chd
sources/
  ki2013/
  soundtrack/
```

For N64, put either or both KI (2013) recordings in `sources/ki2013/`
before building. **Any filename works.** Setup identifies each recording
by its contents.

| Announcer call | Example filename |
| --- | --- |
| “Ultra!” (3.95 seconds) | `ANN_ComboUltra_1.wav` |
| “C-C-C-Combo Breaker!” (2.82 seconds) | `ANN_ComboBreaker.wav` |

Select **Options → Gameplay → Announcer → KI (2013)** in the game.
Each missing call uses the arcade voice. With neither call, the menu hides
the option. Original is the default.

See [Content packs](docs/content-packs.md) for supported recordings and
the full desktop announcer pack.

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
