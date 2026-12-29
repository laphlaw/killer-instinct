# Killer Instinct port

A native port of the arcade game Killer Instinct for macOS, Linux, Windows and... yes, the Nintendo Ultra 64.

## Quick start

### Build an N64 ROM with KI Builder

**Download KI Builder 1.0.1 Beta 6** · [macOS](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.6/KI-Builder-macOS.zip) · [Windows x64](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.6/KI-Builder.exe) · [Release notes and checksums](https://github.com/laphlaw/killer-instinct/releases/tag/ki-builder-v1.0.1-beta.6)

**Upgrading from Beta 5?** Rebuild your ROM with Beta 6 to get the Arcade VS crash fix. Back up your save before replacing the ROM.

1. On Mac, unzip the download and open **KI-Builder.app**. On Windows, run **KI-Builder.exe**.
   - **Mac** — If Apple can’t verify KI-Builder and you trust the download, click **Done**.
     Go to **System Settings → Privacy & Security**, scroll to **KI-Builder** and click **Open Anyway**.
   - **Windows** — If SmartScreen says the app is unrecognized and you trust the download,
     choose **More info → Run anyway** if available.
2. If prompted, click **Install Docker** and finish setting up Docker Desktop.
3. Choose **SummerCart64** or **EverDrive 64 v2.5**. Click **Choose folder…** and select
   the folder with your Killer Instinct v1.5d arcade files. It must contain `kinst.zip` and
   either `kinst.chd` or `kinst.raw`. Subfolders are included.
4. Click **Build Killer Instinct**. The button shows the game version.
   The folder containing your ROM opens automatically.

Builder checks for the latest stable game release each time it opens.
Until the first stable release, it uses the v1.0.1 preview. If the update
check fails, Builder tells you when it uses cached or preview source.
See [how version selection works](tools/ki-builder/README.md#which-game-does-it-build).

**Upgrading from a previous version?** [Back up your high scores](#keep-your-high-scores-when-upgrading) before replacing the ROM on your SD card.

**Using Linux or prefer the command line?** Follow the [Docker build guide](DOCKER.md).

### Tested SummerCart64 compatibility

The **v2.20.2** shown in KI Builder is the SummerCart64 **firmware** version
we tested on a physical N64. The SD card menu (`sc64menu.n64`) has its own
version number.

- **Stock N64FlashcartMenu v0.4.0** opened normally, but the game hung after
  we selected it.
- **N64FlashcartMenu v0.4.0 with [the boot fix from PR #526](https://github.com/n64brew/N64FlashcartMenu/pull/526)**
  launched the same ROM successfully from the SD card.

If your game already launches, keep your current menu. If it hangs with stock
v0.4.0, you can build the patched menu alongside the ROM.

1. Choose **SummerCart64** in KI Builder. Expand **Optional Features** and
   check **Include patched SummerCart64 menu (v0.4.0)**.
2. Click **Build**. KI Builder automatically downloads the
   [official v0.4.0 menu](https://github.com/n64brew/N64FlashcartMenu/releases/tag/V0.4.0),
   verifies its SHA-256 and uses its assets to compile the [patched menu](https://github.com/n64brew/N64FlashcartMenu/commit/1933f3efe74a3169b1cf3f5859ea22a97b84046c).
3. Wait for the confirmation naming both `Killer-Instinct.z64` and
   `sc64menu.n64`. Unchecked builds leave any previous menu in the output
   folder untouched.
4. Power off the N64, remove the SD card and back up its existing
   `sc64menu.n64` to your computer. Copy both output files to the top level
   of the card, replacing the old menu. Eject the card before putting it
   back in the cartridge. To undo the menu change, restore your backup.

KI Builder never installs the menu on the SD card or changes cartridge firmware.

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

The source version builds the local checkout and saves ROMs in its `output/` folder.

1. Choose **SummerCart64** or **EverDrive 64 v2.5** under **Build for**.
2. Click **Choose folder…** and select your [asset folder](BUILD.md#make-the-assets).
   Keep arcade files, soundtracks and announcer recordings together. Builder
   searches subfolders and ZIPs for KI v1.5d ROMs, checks the separate disk
   (`kinst.chd` or `kinst.raw`) and enables each matching KI 2013 call.
   KI2 stages and soundtrack files are for desktop builds only.
3. Expand **Optional Features** to [build the patched SummerCart64 menu](#tested-summercart64-compatibility)
   or review the [KI 2013 announcer](#optional-audio) options. Uncheck either
   call to leave it out. A disabled checkbox means Builder hasn't found the
   matching recording. Add it to your asset folder and click **Choose folder…**
   again. Builder verifies the recording by its contents.
4. **Change Ultra 64 Release Year** is checked by default and uses the included 2025
   recording.
   Uncheck the box to keep the original 1995 announcement.
5. Click **Build**. Docker Desktop starts at this point if needed.
   A successful build replaces files with the same names in the output folder
   without prompting, then opens the folder.
   Follow the SD card instructions for [SummerCart64](DOCKER.md#summercart64)
   or [EverDrive 64 v2.5](DOCKER.md#everdrive-64-v25).

### Optional audio

For [native builds](BUILD.md#make-the-assets), set `ASSET_DIR` in
`~/.config/ki-port/local.toml` to the folder containing your arcade files
and optional recordings. Run `gmake setup` once, then `gmake macos` or
`gmake n64`. For Docker builds, use the folders below.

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

For the **desktop Enhanced credits**, put **The Extreme** and **The Way U Move**
in `sources/soundtrack/`. Setup cuts and joins them automatically. If you
already have the combined `credits.mp3`, that file alone still works.
See [Credits music](docs/content-packs.md#credits-music) for the album and track numbers.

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

## Keep your high scores when upgrading

Version 1.0.1 can read your 1.0.0 save. Your high scores, initials and
settings share one save file on the SD card. Keep a copy on your computer
until you've checked your scores in the new version.

### SummerCart64

1. After saving your initials, wait 10 seconds and let any SD card activity
   finish. Turn off the N64 before removing the card.
2. On your computer, copy `Killer-Instinct.sav` from the card to a backup
   folder. Look beside the ROM or in the `saves/` subfolder. If you renamed
   the ROM, look for the same filename with `.sav` in place of `.z64`.
3. Replace only `Killer-Instinct.z64` with the new SummerCart64 build.
   Keep the old ROM's filename and folder so the menu finds the same save.

### EverDrive 64 v2.5

1. Wait 10 seconds after entering your initials. **Hold Reset for 2–3
   seconds, then release it and wait for the EverDrive menu to return.**
   This copies your save to the SD card. Turn off the N64 and remove the card.
2. Copy the card's `ED64/SAVE/` folder to your computer. Keep the original
   filenames so you can restore just the Killer Instinct save.
3. Replace only `Killer-Instinct-ED-v2.5.z64` with the new EverDrive build,
   keeping the old ROM's filename and folder. Keep `Q7=2` in
   `ED64/save_db.txt` and check **ROM Info** for **Q7** and **EEP16K**
   before launching. See the [EverDrive setup guide](platform/n64/cartridges.md#set-up-eeprom-16k-once).

### Verify or restore your scores

Eject the card, put it back in the powered-off N64 and launch the new ROM.
Check **High Scores** before playing. If your records appear, you're done.

If your scores are missing, follow your cartridge's shutdown steps above.
Check that the ROM still has its original name and location. Copy just the
Killer Instinct save from your backup to its original folder on the card,
keeping its exact filename and extension. Restoring it also rolls back
settings and scores saved since the backup. Eject the card and check
**High Scores** again.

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
