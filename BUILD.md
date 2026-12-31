# Build the native PC port

Choose [macOS](#macos), [Linux](#linux) or [Windows x64](#windows).
For a cartridge ROM, see the [Nintendo 64 port](N64.md).

## Make the assets

Put your own Killer Instinct v1.5d `kinst.zip` and `kinst.chd` (or `kinst.raw`)
in one folder outside the repository. You can include [optional music, announcer
recordings and KI2 stages](docs/content-packs.md) in the same folder.

Run the commands for your platform from the root of your Git clone. Replace
`/path/to/KI Assets` with your folder. Setup creates its own Python environment
and prepares the desktop assets. Repeat setup when you change the input files.

You need Python 3.12+ with pip and venv, GNU Make 4.3+, C and C++ compilers,
`rsync` and FFmpeg 8.0 with libx264 and mpeg1video. For a CHD, install
`chdman` (`brew install rom-tools` on Mac or `sudo apt install mame-tools` on Ubuntu).

## macOS

Install Apple's Command Line Tools and GNU Make (`brew install make`).

```sh
gmake -j4 macos-from-assets ASSET_DIR="/path/to/KI Assets"
open build/macos/Killer-Instinct.app
```

For subsequent builds, run `gmake -j4 macos`.

## Linux

Install GCC/G++, `pkg-config` and the SDL2 development headers.

```sh
make setup TARGET=desktop ASSET_DIR="/path/to/KI Assets"
make -j4 linux-run
```

Run `make linux-run` to play again. The executable is `build/linux/killer-instinct`.

## Windows

Cross-compile on macOS or Linux with x86-64 MinGW-w64 and the SDL2 MinGW SDK.
Use `make` in place of `gmake` on Linux. Point `SDL2_SDK` at the folder
containing `x86_64-w64-mingw32/` and `LICENSE.txt`.

```sh
gmake setup TARGET=desktop ASSET_DIR="/path/to/KI Assets"
gmake -j4 windows SDL2_SDK=/absolute/path/to/SDL2-SDK
```

Copy the entire `build/windows/Killer-Instinct/` folder to the Windows PC
and run `Killer Instinct.exe`. Keep the DLLs and resources beside it.

<details>
<summary>Developer reference (assets, local settings, packaging and verification)</summary>

Setup finds ROMs by content in subfolders and ZIPs. The v1.5d set contains
`ki-l15d.u98` and eight sound ROMs. To check inputs without generating
anything, use `gmake check-assets TARGET=desktop ASSET_DIR="/path/to/KI Assets"`.
You can also save `ASSET_DIR` in [local.toml](#local-machine-settings).
Keep `TARGET=desktop` when running `setup` or `check-assets`. Omitting it
also checks for the N64 developer SDK.

Setup stages files in `build/arcade/` and installs Python dependencies in
`build/asset-python/`. Use `ARCADE_ROM_DIR` and `ARCADE_DISK` to override
the staged inputs. The opening uses the [year recording](content/audio/ultra64/provenance.json)
with arcade audio, falling back to the original if absent. Pass `--year-clip FILE`
to `tools/assets/setup.py` to generate `build/arcade/ultra64-2025-candidate.wav`.

### Optional Killer Instinct 2 stages

Desktop only. Detected automatically anywhere under `ASSET_DIR`, or pass `--ki2-rom-dir /path/to/kinst2` to `tools/assets/setup.py`. Requires the v1.4 `kinst2` set (`ki2-l14.u98`, 8 sound ROMs, `kinst2.chd` or `kinst2.raw`).

### Desktop assets

Run `gmake -j4 desktop-assets` to refresh `build/desktop/Resources/`,
`build/generated/` and `core/generated/`. Override the resource folder with
`DESKTOP_RESOURCES`, `WINDOWS_RESOURCES` for Windows or `KI_RESOURCES` at
Linux launch. The default SDL2 SDK path is `build/windows/deps/SDL2-2.32.10`.

### Local machine settings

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

### Arcade program and RAM

- `gmake arcade-program`: decompresses `ki-l15d.u98` (v1.5d only) into `build/arcade/program.bin`.
- `gmake arcade-ram`: builds RAM snapshots in `build/arcade/ram/` from `program.bin` and `ARCADE_DISK` (falls back to `ARCADE_REFERENCE_DIR/kinst.raw`). Override individual snapshots via [tools/assets/arcade.mk](tools/assets/arcade.mk) (e.g. `ARCADE_MAIN_RAM=/path/to/ram.bin`).

```sh
python3 tools/local_config.py -- gmake arcade-program arcade-ram
```

### Versioned desktop packages

Add `DESKTOP_RELEASE=1` to any desktop build (uses `KI_VERSION` in `version.mk`):

| Platform | Output |
| --- | --- |
| macOS | `build/macos/Killer-Instinct-v<version>.app` |
| Linux | `build/linux/Killer-Instinct-Linux-v<version>` |
| Windows | `build/windows/Killer-Instinct-Windows-v<version>/` |

### Fidelity checks

Run after changes to `core/` or shared `runtime/` (needs desktop assets, headers, and `ARCADE_REFERENCE_DIR`):

```sh
gmake verify-fidelity
```

Runs core tests, host checks, move/command matrices, and the [arcade reference suite](tests/reference/README.md). Logs go to `build/verification/`. Matrix fixtures in `tests/fixtures/` record port behavior; update intended changes with `--write-expected` and review the diff.

</details>
