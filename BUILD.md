# Build

## KI Builder (recommended for N64)

Use the [app](tools/ki-builder/README.md) or [one command](docs/native-builder.md)
to build from a folder containing `kinst.zip` and `kinst.chd` (or `kinst.raw`).
KI Builder prepares the assets and tools for you. The [published Beta 6 app](tools/ki-builder/README.md#download)
uses Docker. From a Git clone, both the app and CLI default to Native.

For a playable ROM you can stop there. The rest of this guide covers desktop
builds and manual development using Make.

## Native builds

For **desktop**, [prepare the assets](#make-the-assets) and follow the steps for
[macOS](#macos), [Linux](#linux) or [Windows](#windows). For **N64 development**,
follow [the manual SDK and build instructions](#n64).

Run these targets from the repo root with GNU Make 4.3+ (`gmake` on macOS, `make` on Linux).

| Target | Command | Output |
| --- | --- | --- |
| N64 (Ares / SummerCart64) | `gmake -j8 n64` | `build/n64-game/Killer-Instinct.z64` |
| N64 (EverDrive 64 v2.5) | `gmake -j8 n64 N64_EVERDRIVE_V25=1` | `build/n64-game/Killer-Instinct-ED-v2.5.z64` |
| macOS | `gmake -j4 macos` | `build/macos/Killer-Instinct.app` |
| Linux | `make -j4 linux` | `build/linux/killer-instinct` |
| Windows x86-64 (cross) | `gmake -j4 windows` | `build/windows/Killer-Instinct/Killer Instinct.exe` |

Default target is `macos`. Unit tests and formatting checks run without assets ([Contributing](CONTRIBUTING.md#set-up)).

## Make the assets

Keep your arcade files and optional recordings together outside the checkout. Only the KI1 v1.5d ROMs (`ki-l15d.u98`, sound ROMs `u10-l1`–`u36-l1`) and disk (`kinst.chd` or `kinst.raw`) are required. Setup searches subfolders and ZIPs by content, so filenames don't matter.

```text
KI Assets/
  kinst.zip
  kinst.chd
  soundtrack/   (optional desktop music)
  ki2013/       (optional announcer recordings; CS + MW for full desktop pack)
  kinst2/       (optional KI2 v1.4 set for desktop stages)
```

One-command macOS asset prep + build:

```sh
gmake -j4 macos-from-assets ASSET_DIR="$HOME/Documents/KI Assets"
```

Or set `ASSET_DIR = "~/Documents/KI Assets"` in [local.toml](#local-machine-settings), then use:
- `gmake setup` (`TARGET=desktop` or `TARGET=n64` to limit platform) — run once per checkout and after adding files.
- `gmake check-assets` (optional `TARGET=...`) — check inputs without generating assets.
- `gmake macos` / `gmake n64` — reuse prepared assets. (Start in a fresh checkout to test an asset folder in isolation.)
- One-off without `local.toml`: `python3 tools/assets/setup.py --rom-dir /path/to/kinst [--target desktop|n64] [--check]`.

Details:
- Tools needed: `chdman` (`brew install rom-tools` / `apt install mame-tools`) for `.chd`; FFmpeg 8.0 with `libx264` for FMVs.
- Stages arcade files in `build/arcade/` (override with `ARCADE_ROM_DIR` / `ARCADE_DISK`), installs Python deps into `build/asset-python`, and builds optional packs ([content-packs.md](docs/content-packs.md)).
- Generates the 2025 opening narration from arcade audio + [year recording](content/audio/ultra64/provenance.json) (falls back to original if absent). Pass `--year-clip FILE` to render a candidate to `build/arcade/ultra64-2025-candidate.wav`.

### Optional Killer Instinct 2 stages

Desktop only. Detected automatically anywhere under `ASSET_DIR`, or pass `--ki2-rom-dir /path/to/kinst2` to `tools/assets/setup.py`. Requires the v1.4 `kinst2` set (`ki2-l14.u98`, 8 sound ROMs, `kinst2.chd` or `kinst2.raw`).

## Local machine settings

Shared across worktrees (requires Python 3.11+; override path with `KI_LOCAL_CONFIG`):

```sh
config_dir="${XDG_CONFIG_HOME:-$HOME/.config}/ki-port"
mkdir -p "$config_dir"
cp -n local.example.toml "$config_dir/local.toml"
```

Make targets such as `gmake setup`, `gmake check-assets` and `gmake verify-release` read `local.toml` automatically, as does the SummerCart uploader. KI Builder takes its game files from the folder you select. Wrap other commands that read environment variables as follows.

```sh
python3 tools/local_config.py -- gmake test-reference
```

Precedence: CLI flags > env vars > `local.toml` > defaults. With `KI_LOCAL_CONFIG` set, SummerCart env vars must match the file.

## Arcade program and RAM

- `gmake arcade-program`: decompresses `ki-l15d.u98` (v1.5d only) into `build/arcade/program.bin`.
- `gmake arcade-ram`: builds RAM snapshots in `build/arcade/ram/` from `program.bin` and `ARCADE_DISK` (falls back to `ARCADE_REFERENCE_DIR/kinst.raw`). Override individual snapshots via [tools/assets/arcade.mk](tools/assets/arcade.mk) (e.g. `ARCADE_MAIN_RAM=/path/to/ram.bin`).

```sh
python3 tools/local_config.py -- gmake arcade-program arcade-ram
```

## N64

For a regular ROM build, use [KI Builder](tools/ki-builder/README.md). The following steps use a developer SDK and write to `build/n64-game/`.

Self-contained 64 MiB ROM with embedded FMVs, full No Mercy / Humiliation frames, and half-width timeout reactions. Requires an 8 MiB Expansion Pak.

1. Install [host prerequisites](platform/n64/setup.md#local-prerequisites), SDK, and assets:

   ```sh
   python3 tools/setup_n64.py
   python3 tools/assets/setup.py --rom-dir /path/to/kinst --target n64
   ```

2. Build:

   ```sh
   gmake -j8 n64
   ```

   - EverDrive 64 v2.5: add `N64_EVERDRIVE_V25=1` ([EEPROM setup](platform/n64/cartridges.md#save-on-an-everdrive-64-v25)).
   - Separate comparison dir: `N64_GAME_OUT="$PWD/build/n64-comparison"`.
   - Versioned release ROM (`Killer-Instinct-N64-v<version>.z64` from `version.mk`): add `N64_RELEASE=1`.

3. Before SummerCart64 upload, verify the exact ROM SHA-256 against its Ares receipt:

   ```sh
   rom="$PWD/build/n64-game/Killer-Instinct.z64"
   receipt=/absolute/path/to/ares-verification.json
   sha=$(shasum -a 256 "$rom" | awk '{print $1}')
   test "$(basename "$rom")" = "Killer-Instinct.z64" &&
   python3 platform/n64/tools/hardware/upload_summercart.py --dry-run \
     --rom "$rom" --ares-acceptance "$receipt" --expected-sha256 "$sha"
   ```

   Then follow [Install on a SummerCart64](platform/n64/cartridges.md#install-on-a-summercart64).

## Desktop assets

```sh
gmake -j4 desktop-assets
```

Populates `build/desktop/Resources/` (`assets/`, `presentation/`, `DCS-LICENSE.txt`), `build/generated/`, and `core/generated/` (all untracked). Needs `rsync`.

## macOS

```sh
gmake -j4 macos
open build/macos/Killer-Instinct.app
```

Runs `desktop-assets` automatically. Reuse an existing bundle with `DESKTOP_RESOURCES=/path/to/Resources`.

## Linux

Requires GCC/G++, `pkg-config`, SDL2 dev headers, and generated headers.

```sh
make linux-run
```

Uses `build/desktop/Resources/` by default; override with `KI_RESOURCES`.

## Windows

Cross-builds with x86-64 MinGW-w64, SDL2 MinGW SDK (default `build/windows/deps/SDL2-2.32.10`), `rsync`, and `gmake desktop-assets`.

```sh
gmake -j4 windows SDL2_SDK=/absolute/path/to/SDL2-SDK
```

Override bundle with `DESKTOP_RESOURCES` or `WINDOWS_RESOURCES`. Copy the entire `build/windows/Killer-Instinct/` folder to Windows (the `.exe` needs the DLL and resource folders next to it).

## Versioned desktop packages

Add `DESKTOP_RELEASE=1` to any desktop build (uses `KI_VERSION` in `version.mk`):

| Platform | Output |
| --- | --- |
| macOS | `build/macos/Killer-Instinct-v<version>.app` |
| Linux | `build/linux/Killer-Instinct-Linux-v<version>` |
| Windows | `build/windows/Killer-Instinct-Windows-v<version>/` |

## Fidelity checks

Run after changes to `core/` or shared `runtime/` (needs desktop assets, headers, and `ARCADE_REFERENCE_DIR`):

```sh
gmake verify-fidelity
```

Runs core tests, host checks, move/command matrices, and the [arcade reference suite](tests/reference/README.md). Logs go to `build/verification/`. Matrix fixtures in `tests/fixtures/` record port behavior; update intended changes with `--write-expected` and review the diff.
