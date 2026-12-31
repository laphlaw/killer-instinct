# N64 development setup

[N64 overview](README.md)

For a playable ROM, follow the [N64 build guide](../../N64.md). The steps
below install a separate SDK for development with Make.

## Local prerequisites

Needs macOS or Linux, Python 3.12+, Git, `curl`, `patch`, host C/C++, and GNU Make 4.3+:

- **macOS:** Xcode CLT, Homebrew, `brew install make` (`gmake`). Libdragon's script installs remaining GCC deps via Homebrew.
- **Ubuntu 24.04:** `sudo apt install build-essential bzip2 ca-certificates curl file git libmpc-dev libmpfr-dev patch perl python3 texinfo zlib1g-dev`.
- **Assets/ROM:** also install NumPy, `liblz4`, `libzstd`, and FFmpeg 8.0 with libx264 and mpeg1video. For CHD input install `chdman`.

Install the toolchain and SDK (run from repo root; `-j4` limits parallelism):

```sh
python3 tools/setup_n64.py
```

- Pinned versions: GCC `14.2.0`, libdragon `39d0d6096130836a65710da6730290701d060272`, Tiny3D `222c3f13ed1bf99e91b83604385d9d4b864946d9`.
- Default root: `~/.local/share/libdragon` (keep outside the repo). Re-running reuses compatible installs and stops on version conflicts or dirty checkouts.
- Override root with an absolute, spaceless `N64_SDK_ROOT` (Make also honors `N64_INST`, `N64_GCCPREFIX`, `LIBDRAGON_SRC`, `T3D_SRC`; see [sdk.mk](mk/sdk.mk)).

| Directory | Contents |
| --- | --- |
| `toolchain/` | Cross-compiler + binutils (`bin/mips64-elf-gcc`) |
| `sdk/` | Installed libdragon SDK (`include/n64.mk`) |
| `src/libdragon/` | Matching libdragon source |
| `src/tiny3d/` | [Tiny3D](third_party/tiny3d/README.md) source (logos, Chicago Rooftop falls) |

## Build the game

1. Prepare the assets from your KI v1.5d folder. Run these commands from the repository root. Use `make` on Linux. With `ASSET_DIR` set, you can also run `gmake setup TARGET=n64`.

   ```sh
   python3 tools/assets/setup.py --rom-dir "/path/to/KI Assets" --target n64
   ```

2. Build the SummerCart64 or Ares ROM in `build/n64-game/`.

   ```sh
   gmake -j8 n64
   ```

   - EverDrive 64 v2.5: add `N64_EVERDRIVE_V25=1` ([EEPROM setup](cartridges.md#save-on-an-everdrive-64-v25)).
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

   Then follow [Install on a SummerCart64](cartridges.md#install-on-a-summercart64).

See [media.md](media.md) for asset details and [testing.md](testing.md) for Ares QA.

<details>
<summary>Optional developer build with Make in WSL 2</summary>

This separate Ubuntu workflow has not been tested end to end.

In an Administrator PowerShell (skip if Ubuntu 26.04 is already installed):

```powershell
wsl --install -d Ubuntu-26.04
```

Restart if prompted, then open **Ubuntu 26.04** and create a Linux user. See [Ubuntu WSL docs](https://ubuntu.com/wsl/docs/stable/howto/install-ubuntu-wsl2/) if that version isn't found.

With your arcade files in `C:\kinst`, run these commands in Ubuntu.

```bash
sudo apt update
sudo apt install -y build-essential bzip2 ca-certificates curl file git libmpc-dev libmpfr-dev patch perl python3 python3-venv texinfo zlib1g-dev ffmpeg mame-tools liblz4-1 libzstd1

cd ~
git clone https://github.com/laphlaw/killer-instinct.git
cd killer-instinct
python3 tools/setup_n64.py -j4
python3 tools/assets/setup.py --rom-dir /mnt/c/kinst --target n64
```

Wait for **All assets are ready**, then build in Ubuntu.

```bash
source build/asset-python/bin/activate
make -j4 n64
explorer.exe "$(wslpath -w "$PWD/build/n64-game")"
```

For EverDrive 64 v2.5, add `N64_EVERDRIVE_V25=1` to the Make command.

</details>
