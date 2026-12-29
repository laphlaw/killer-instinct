# Build Killer Instinct

**Building for a flash cartridge?** Follow the N64 guide for
[Windows](N64-Windows.md) or [Mac](N64.md).

Run commands from the repository root. Use GNU Make 4.3 or newer. The
examples use `gmake`, the name Homebrew installs on macOS. Use `make` for
desktop commands where it is GNU Make.

| Request | Build command | Build output |
| --- | --- | --- |
| N64, Ares, or SummerCart playtest | `gmake -j8 n64` | `build/n64-game/Killer-Instinct.z64` |
| [EverDrive 64 v2.5](platform/n64/cartridges.md#save-on-an-everdrive-64-v25) | `gmake -j8 n64 N64_EVERDRIVE_V25=1` | `build/n64-game/Killer-Instinct-ED-v2.5.z64` |
| macOS | `gmake -j4 macos` | `build/macos/Killer-Instinct.app` |
| Linux | `make -j4 linux` on Linux | `build/linux/killer-instinct` |
| Windows x86-64 | `gmake -j4 windows` | `build/windows/Killer-Instinct/Killer Instinct.exe` |

Use an explicit target. The default target builds the macOS app.
Prepare the assets before building. The [unit tests and format
check](README.md#quick-start) run without game assets.

## Make the assets

For native builds, keep your files together outside the checkout. Only the
arcade ROMs and disk are required. Setup searches subfolders and ZIP files,
so the optional recordings can keep their original names.

```text
KI Assets/
  kinst.zip
  kinst.chd
  soundtrack/   (optional desktop music)
  ki2013/       (optional announcer recordings)
  kinst2/       (optional KI2 arcade set for desktop stages)
```

On Mac, prepare the assets and build the app in one command.

```sh
gmake -j4 macos-from-assets ASSET_DIR="$HOME/Documents/KI Assets"
```

Folder names are examples. Setup recognizes both arcade sets by their
contents, cuts the [supported soundtrack recordings](sources/README.md)
into game cues and combines the credits tracks. For the full KI 2013
announcer, include both the Classic (CS) and New (MW) recordings. The
project supplies the Super Combo clip. Check the setup summary for missing
optional packs. The app is in `build/macos/Killer-Instinct.app`.

To omit the path on future runs, set it in
[your local settings](#local-machine-settings).

```toml
ASSET_DIR = "~/Documents/KI Assets"
```

Run `gmake macos-from-assets` after adding files or `gmake macos` to
reuse prepared assets. To check a folder in isolation, start in a fresh
checkout. Setup can reuse previously installed packs in an existing checkout.

For separate preparation, run `gmake setup` once per checkout and again after adding inputs.
Use `gmake setup TARGET=desktop` or `gmake setup TARGET=n64` to prepare only
one platform. Use `gmake check-assets` with the same optional `TARGET` to
check inputs without generating assets. Then build with `gmake macos` or
`gmake n64`. Regular builds reuse prepared files.

For a one-off setup without TOML, point the setup command at your MAME `kinst` folder. Choose `--target desktop`
for macOS, Linux or Windows, or `--target n64` for Nintendo 64. By default
the command prepares both.

```sh
python3 tools/assets/setup.py --rom-dir /path/to/kinst --target desktop
```

The folder needs the v1.5d boot ROM `ki-l15d.u98`, the sound ROMs `u10-l1`
to `u36-l1`, and the hard disk as `kinst.chd` or an extracted `kinst.raw`.
Files are recognized by their contents, so names and `.zip` files do not
matter. The command names any file that is missing, damaged or from another
version of the game. Extracting `kinst.chd` needs `chdman` from MAME's tools
(`brew install rom-tools` on macOS or `sudo apt install mame-tools` on
Debian and Ubuntu). The FMVs need FFmpeg 8.0 with libx264. Add `--check`
to check the inputs and tools before generating assets.

Setup stages the arcade files in `build/arcade/` and installs the pinned
[Python packages](tools/assets/requirements.txt) in `build/asset-python`.
The build uses the staged files unless you set `ARCADE_ROM_DIR` or
`ARCADE_DISK` to override them. Setup also looks for [optional audio
recordings](sources/README.md) and reports which packs it can build.

The Enhanced presentation and N64 build use a version of the arcade opening
narration with the year changed to 2025. Setup makes it from the arcade audio
and a [year recording](content/audio/ultra64/provenance.json), and reports
any generation error. The game uses the original narration if the generated
file is absent. Use `--year-clip FILE` to render a candidate to
`build/arcade/ultra64-2025-candidate.wav` for listening.

### Optional Killer Instinct 2 stages

Desktop setup automatically detects KI2 anywhere under `ASSET_DIR` by its
boot ROM or disk. To use a separate location, pass
`--ki2-rom-dir /path/to/kinst2` to `tools/assets/setup.py`. The MAME `kinst2` set needs the v1.4 boot ROM `ki2-l14.u98`,
eight sound ROMs and `kinst2.chd` or an extracted `kinst2.raw`.

## Local machine settings

Copy [local.example.toml](local.example.toml) to `ki-port/local.toml` under
`XDG_CONFIG_HOME` (defaults to `~/.config`). Fill in the settings you use.
Worktrees on the machine share that file. Set `KI_LOCAL_CONFIG` to select
a different file.
Reading TOML requires Python 3.11 or newer.

```sh
config_dir="${XDG_CONFIG_HOME:-$HOME/.config}/ki-port"
mkdir -p "$config_dir"
cp -n local.example.toml "$config_dir/local.toml"
```

The root build commands, `gmake setup`, `gmake check-assets` and
`gmake verify-release` read this file automatically. The guarded SummerCart
uploader reads its connection settings directly.
Pass the exact ROM and matching Ares receipt for each upload. Use the
wrapper for other commands that accept these environment variables.

```sh
python3 tools/local_config.py -- gmake test-reference
```

Command-line flags take priority, followed by environment variables, the
local file, and tool defaults. With `KI_LOCAL_CONFIG` set, SummerCart
connection settings in the environment must match that file. Keep original ROMs
and reference captures outside the repository and put their paths in the file.

## Arcade program and RAM

The asset step starts from your MAME `kinst` ROM folder, which
`ARCADE_ROM_DIR` names, or the copy the setup command makes. The arcade
program is stored compressed in the boot ROM, `ki-l15d.u98`.
`gmake arcade-program` runs the boot ROM's start-up code to rebuild it as
`build/arcade/program.bin`. The build reuses the image until the ROM or tool
changes. If it finds a boot ROM other than v1.5d, it reports the version and
stops.

Most asset tools read a snapshot of the arcade's RAM at a moment in the game,
such as a fight or the character selection screen. `gmake arcade-ram` builds
those snapshots in `build/arcade/ram/` from the program and the disk image
`kinst.raw`, which `ARCADE_DISK` names. It defaults to the setup command's
copy, or else to `kinst.raw` in `ARCADE_REFERENCE_DIR`. The asset rules
build them when needed. To use another snapshot, set its variable from
[tools/assets/arcade.mk](tools/assets/arcade.mk), for example
`ARCADE_MAIN_RAM=/path/to/ram.bin`.

```sh
python3 tools/local_config.py -- gmake arcade-program arcade-ram
```

## N64

For an SD card, choose [Windows](N64-Windows.md) or [Mac](N64.md).
The steps below cover developer verification and release builds.

The N64 target builds the self-contained KI1 game with embedded FMVs within
the 64 MiB budget. Both development and release ROMs include the original
animation frames and colors for all No Mercies and Humiliations. Timeout
reactions keep every frame with half horizontal body detail. The game
requires an 8 MiB Expansion Pak.

1. Install the [host prerequisites](platform/n64/setup.md#local-prerequisites).
   Run the SDK installer once, then [make the assets](#make-the-assets)
   and [cartridge media](platform/n64/media.md#cartridge-media) from your arcade files.

   ```sh
   python3 tools/setup_n64.py
   python3 tools/assets/setup.py --rom-dir /path/to/kinst --target n64
   ```
2. Build the game.

   ```sh
   gmake -j8 n64
   ```

   The default output is `build/n64-game/Killer-Instinct.z64` for SummerCart64
   and Ares. For EverDrive 64 v2.5, add `N64_EVERDRIVE_V25=1` and follow
   the [EEPROM setup](platform/n64/cartridges.md#save-on-an-everdrive-64-v25).
   Each invocation selects one ROM and leaves the other variant in place.

   For a clean comparison build, choose a separate output directory with
   `N64_GAME_OUT="$PWD/build/n64-comparison"`.
3. Record the Git commit, any working-tree changes, and the SHA-256 of the
   ROM. Run the focused Ares check against that exact image and keep its
   receipt with the build. A later build uses the same filename, so verify
   the receipt against the current ROM before handoff. The following
   preflight and installation steps apply to SummerCart64 only.

   ```sh
   rom="$PWD/build/n64-game/Killer-Instinct.z64"
   receipt=/absolute/path/to/ares-verification.json
   sha=$(shasum -a 256 "$rom" | awk '{print $1}')
   test "$(basename "$rom")" = "Killer-Instinct.z64" &&
   python3 platform/n64/tools/hardware/upload_summercart.py --dry-run \
     --rom "$rom" --ares-acceptance "$receipt" --expected-sha256 "$sha"
   ```

4. Follow the [SummerCart installation guide](platform/n64/cartridges.md#install-on-a-summercart64)
   for a verified SD copy or a guarded live reload. Report the installed
   filename and its SHA-256. For performance comparisons, use the same stage
   and test sequence on both builds and report Ares and physical N64 results
   separately.

For an official N64 release, run `gmake -j8 n64 N64_RELEASE=1`. This also
creates `build/n64-game/Killer-Instinct-N64-v<version>.z64`, using `KI_VERSION`
from `version.mk`. For SummerCart, verify and install `Killer-Instinct.z64`.

## Desktop assets

Run this on the machine with the local extracted arcade assets and content pack
files. Use GNU Make, Python 3 and `rsync`.

```sh
gmake -j4 desktop-assets
```

This prepares `build/desktop/Resources/` with `assets/`, `presentation/`
and `DCS-LICENSE.txt`. It also prepares the desktop compile-time headers under
`build/generated/` and the core tables under `core/generated/`, which Git does
not track. When building from another checkout or machine, make those headers
available in that checkout along with the prepared resource bundle. The default
macOS build and the N64 builds make the core tables themselves when they are
missing.

## macOS

Use GNU Make and Apple's compiler and SDK. The default build runs the desktop
asset step and bundles the result. To reuse a prepared bundle, pass
`DESKTOP_RESOURCES=/absolute/path/to/Resources` to the build.

```sh
gmake -j4 macos
open build/macos/Killer-Instinct.app
```

## Linux

Use GNU Make, GCC, G++, `pkg-config`, SDL2 development headers, and the prepared
generated headers. Run `make linux-run` to build and launch with the prepared
`build/desktop/Resources/` bundle. Set `KI_RESOURCES` to use a different bundle.

```sh
make linux-run
```

## Windows

Cross-build with GNU Make, an x86-64 MinGW-w64 toolchain, the SDL2 MinGW
development SDK, `rsync` and the prepared generated headers. Set
`SDL2_SDK` to the extracted SDK directory containing `x86_64-w64-mingw32/`
and `LICENSE.txt`. The default is `build/windows/deps/SDL2-2.32.10`.
Prepare `build/desktop/Resources/` with `gmake desktop-assets` before building.
Set `DESKTOP_RESOURCES` or `WINDOWS_RESOURCES` to use a different bundle.

```sh
gmake -j4 windows SDL2_SDK=/absolute/path/to/SDL2-SDK
```

Copy the entire `build/windows/Killer-Instinct/` directory to Windows and run
`Killer Instinct.exe` there. The game needs the DLL and resource folders beside
the executable.

## Versioned desktop packages

For a release, add `DESKTOP_RELEASE=1` to the usual build command. For example,
`gmake -j4 windows DESKTOP_RELEASE=1` also creates the versioned Windows
package. The artifact names use `KI_VERSION` from `version.mk`.

| Platform | Versioned output |
| --- | --- |
| macOS | `build/macos/Killer-Instinct-v<version>.app` |
| Linux | `build/linux/Killer-Instinct-Linux-v<version>` |
| Windows | `build/windows/Killer-Instinct-Windows-v<version>/` |

These commands prepare local artifacts for publication.

## Fidelity checks

Run these for any change to compiled code in `core/` or shared `runtime/`.

```sh
gmake verify-fidelity
```

This needs the prepared desktop assets and headers, and
`ARCADE_REFERENCE_DIR` set in the shell or `local.toml`. It runs the core
tests, the host checks, the move and command matrices, and the
[arcade reference suite](tests/reference/README.md), prints a result for each,
and exits nonzero if any fails. Logs go under `build/verification/`.

The matrices compare the game with results recorded in `tests/fixtures/`. Those
record the port's own behavior, not arcade captures. After confirming that a
change is intended, rerun the matrix tool with `--write-expected` and review
the fixture diff.
