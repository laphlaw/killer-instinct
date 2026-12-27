# Killer Instinct port

A native port of the arcade game Killer Instinct for macOS, Linux, Windows and... yes, the Nintendo Ultra 64.

## Quick start

### Build an N64 ROM with KI Builder for Mac

[Download KI Builder for macOS (beta)](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.1/KI-Builder-macOS.zip)
· [Release notes and checksum](https://github.com/laphlaw/killer-instinct/releases/tag/ki-builder-v1.0.1-beta.1)

KI Builder supports Apple silicon and Intel Macs. Extract the ZIP and open
**KI-Builder.app**. The app is ad hoc signed and has not been notarized by
Apple. You can [inspect the builder source](tools/ki-builder/) or
[run it from source](#ki-builder-window).

If Docker Desktop is missing, choose **Install Docker** or install it yourself.
KI Builder checks the official download and verifies the installer signature.
Approve the macOS administrator prompt and complete Docker's first-run setup.
KI Builder can start Docker in the background and leaves login settings alone.

[Choose your cartridge and files](#ki-builder-window). KI Builder downloads the
matching game source from GitHub, verifies it against the packaged source digest
and caches it for reuse. Your arcade files and optional recordings stay local.
Finder reveals the finished ROM in `~/KI-Builder/output`.

Docker stays open between builds. **Quit Docker too** is checked by default
when you quit KI Builder, even if Docker Desktop was already open. Uncheck it
to leave Docker running. The app checks for running containers and other Docker
commands before stopping Docker.

### Build an N64 ROM with Docker

Use the same steps on **Windows, Mac or Linux**. You need your own Killer
Instinct v1.5d arcade files and an Expansion Pak to play on a console.

1. [Install Docker](https://docs.docker.com/get-started/get-docker/) and start it.
   Use Docker Desktop on Windows or Mac, or Docker Engine with the Compose
   plugin on Linux. Use Linux containers. We recommend giving Docker
   8 GB of memory and 20 GB of free disk space for the first build.
2. [Download the source ZIP](https://github.com/laphlaw/killer-instinct/archive/refs/heads/main.zip)
   and extract it. Open the folder containing `compose.yaml`.
   On Mac, you can use the [KI Builder window](#ki-builder-window) instead of steps 3–5.
3. Create a folder called `roms` there. Put **`kinst.zip`** (boot and sound
   ROMs) and **`kinst.chd`** (or `kinst.raw`) inside. Leave `kinst.zip` zipped.
   Optionally, put either or both KI (2013) announcer recordings in
   `sources/ki2013/`. See
   [optional audio](#optional-audio) below.
4. Open a terminal in the folder containing `compose.yaml`. On Windows,
   right-click in the folder and choose **Open in Terminal**. On Mac,
   right-click the folder in Finder and choose **New Terminal at Folder**
   under **Services**.
5. Run **one** command below. Wait for **Ready** before copying the ROM.
   If Docker says `output clipped`, keep waiting. Missing announcer clips use the arcade voice.

Docker automatically downloads the prebuilt N64 tools for your computer
(AMD64 or ARM64) from GitHub Container Registry. It caches them for later
builds. The game is built locally.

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
read-only access to `roms/` and `sources/`. The FMVs are inside the ROM. If a build
fails, fix the reported problem and run the same command again.

Prefer to build without Docker? See [Windows with WSL](N64-Windows.md)
or [Mac](N64.md). For desktop builds, start with
[your arcade files](BUILD.md#make-the-assets).

### KI Builder window

If you downloaded KI Builder, skip to step 1. To run the Mac UI from a
source checkout, use Python 3.13 with Tk and Docker Desktop. From the checkout
folder, run

```sh
python3 -m venv build/builder-venv
source build/builder-venv/bin/activate
python3 -m pip install -r tools/ki-builder/requirements.txt
python3 tools/ki-builder/main.py
```

The [Mac packaging workflow](.github/workflows/rom-builder.yml) shows how
the app is built and checked. The source version builds the local checkout
and saves ROMs in its `output/` folder.

1. Choose **SummerCart64** or **EverDrive 64 v2.5** under **Build for**.
2. Choose `kinst.zip` and either `kinst.chd` or `kinst.raw` from your computer.
3. Expand **Optional Features** to customize the audio. For the optional
   [KI (2013) announcer](#optional-audio), check **Include Alt. Ultra Combo Announcer**
   or **Include Alt. Combo Breaker Announcer** to choose a clip. Uncheck it
   to skip the clip without clearing the selection.
   You can use either clip, both, or neither. KI Builder checks the SHA-256
   for each slot. Choose **Use anyway** to try a custom WAV, FLAC, AIFF, MP3
   or Ogg recording. Timing and volume may differ. The limits are 123,492
   samples for Ultra Combo (about 3.95 seconds) and 88,073 for Combo Breaker
   (about 2.82 seconds) at 31,250 Hz. Each encoded clip must fit in 32 KiB.
4. **Change Ultra 64 Release Year** is checked by default and uses the included 2025
   recording.
   Uncheck the box to keep the original 1995 announcement.
5. Click **Build**. When the ROM is ready, its folder opens automatically.
   Follow the SD card instructions above for your cartridge.

### Optional audio

N64 builds use arcade music and skip `sources/soundtrack/`. Desktop builds
can use the optional soundtrack. Both setups search subfolders and ZIP archives.
Docker includes all the audio tools. Keep your filenames and use the usual
build command.

```text
roms/
  kinst.zip
  kinst.chd
sources/
  ki2013/
  soundtrack/
```

For N64 command-line builds, put either or both KI (2013) recordings in `sources/ki2013/`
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

The N64 ROM includes the FMVs and requires an 8 MiB Expansion Pak. Desktop
builds offer optional [music and announcer packs](docs/content-packs.md) and
[Killer Instinct 2 stages](BUILD.md#optional-killer-instinct-2-stages).

## Random fighter select

On the character select screen, hold **Up** and press **Start**. The portraits
spin and lock in a fighter automatically. All 11 fighters are eligible,
including Eyedol. In Practice, repeat the input to pick a random dummy.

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
