# KI Builder

GUI wrapper around Docker Desktop for building N64 ROMs on macOS and Windows x64 (beta).

## Download

**KI Builder 1.0.1 Beta 6** · [macOS](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.6/KI-Builder-macOS.zip) · [Windows x64](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.6/KI-Builder.exe) · [Release notes and checksums](https://github.com/laphlaw/killer-instinct/releases/tag/ki-builder-v1.0.1-beta.6)

> **Upgrading from Beta 5?** Rebuild with Beta 6 for the Arcade VS crash fix. [Back up your save](../../platform/n64/cartridges.md#keep-your-high-scores-when-upgrading) before replacing the ROM.

1. Unzip and open **KI-Builder.app** (macOS) or run **KI-Builder.exe** (Windows).
   - **macOS Gatekeeper:** click **Done**, then **System Settings → Privacy & Security → Open Anyway**.
   - **Windows SmartScreen:** click **More info → Run anyway**.
2. Click **Install Docker** if prompted (use Linux containers on Windows).
3. Select **SummerCart64** or **EverDrive 64 v2.5**, click **Choose folder…**, and pick a folder containing `kinst.zip` and `kinst.chd` (or `kinst.raw`). Subfolders and ZIPs are scanned automatically.
4. Click **Build Killer Instinct**. Docker Desktop starts if needed, replaces matching filenames in the output folder, and opens the folder when done.

On Linux or prefer CLI? Use [DOCKER.md](../../DOCKER.md).

## Using KI Builder

- **Choose folder…:** point at the same [asset folder](../../BUILD.md#make-the-assets) used for native builds. Detects KI v1.5d ROMs (zipped or loose), separate CHD/raw disk, and verified KI (2013) Ultra Combo / Combo Breaker clips by content (even renamed or zipped). Each clip is enabled independently; uncheck to omit, or add files and re-select the folder. KI2 stages and desktop music are skipped.
- **Optional Features:** toggle recognized [KI (2013) announcer](../../docs/content-packs.md) clips, or (SummerCart64 only) **Include patched SummerCart64 menu (v0.4.0)**.
- **Change Ultra 64 Release Year:** on by default (2025); uncheck for original 1995.
- **SD card install:** [SummerCart64](../../DOCKER.md#summercart64) · [EverDrive 64 v2.5](../../DOCKER.md#everdrive-64-v25).

## Which game does it build?

Starting with Beta 5, packaged apps check GitHub on startup for the highest stable game tag (`vX.Y.Z`). The header shows the Builder version; the Build button shows the selected game version (restart to re-check).

- On Build, verifies the source against the commit's Git file list and `version.mk`.
- If GitHub is unreachable, falls back to the last verified stable source in `~/KI-Builder/cache` (Docker tools and the optional SummerCart64 menu still need internet if not cached).
- Before the first stable game release, uses the packaging commit labeled as a preview. Launch with `--pinned` to force the packaging commit for testing.

## Tested SummerCart64 compatibility

Tested on a physical N64 with SummerCart64 firmware **v2.20.2**:
- Stock **N64FlashcartMenu v0.4.0** hung after selecting the ROM.
- **v0.4.0 with [PR #526](https://github.com/n64brew/N64FlashcartMenu/pull/526)** launched normally.

If your game already launches, keep your current menu. Otherwise:
1. Select **SummerCart64**, expand **Optional Features**, and check **Include patched SummerCart64 menu (v0.4.0)**.
2. Click **Build**. Builder downloads the [official v0.4.0 menu](https://github.com/n64brew/N64FlashcartMenu/releases/tag/V0.4.0), verifies size and SHA-256, and compiles the [patched `sc64menu.n64`](https://github.com/n64brew/N64FlashcartMenu/commit/1933f3efe74a3169b1cf3f5859ea22a97b84046c) beside `Killer-Instinct.z64`.
3. Power off the N64, back up the SD card's existing `sc64menu.n64`, and copy both output files to the SD root. (KI Builder never writes to your SD card or modifies cartridge firmware.)

## Run from source

Requires Python 3.13 with Tk and Docker Desktop. Builds the local checkout and writes ROMs to `output/`.

```sh
python3 -m venv build/builder-venv
source build/builder-venv/bin/activate
python3 -m pip install -r tools/ki-builder/requirements.txt
python3 tools/ki-builder/main.py
```

## Windows x64 beta

Package locally in PowerShell (64-bit Python 3.13) → `build/builder/dist/KI-Builder.exe`:

```powershell
py -3.13 -m venv build/builder-venv
build/builder-venv/Scripts/python.exe -m pip install -r tools/ki-builder/requirements.txt
build/builder-venv/Scripts/python.exe tools/ki-builder/package_builder.py
```

## Package for macOS

See [RELEASING.md](../../RELEASING.md).

## Source guide

| File | Role |
| --- | --- |
| [main.py](main.py) / [builder_window.py](builder_window.py) | Entry point and Tk UI |
| [asset_folder.py](asset_folder.py) | Single-folder ROM/disk/audio scanner |
| [builder.py](builder.py) | Stages inputs and invokes [build-n64.sh](../docker/build-n64.sh) |
| [game_releases.py](game_releases.py) | Stable game version discovery and offline fallback |
| [builder_source.py](builder_source.py) | Downloads and verifies pinned source |
| [docker_setup.py](docker_setup.py) / [docker_session.py](docker_session.py) | Docker install and startup |
| [announcer.py](announcer.py) | Validates optional voice clips |
| [build_progress.py](build_progress.py) | Parses build logs for progress |
| [package_builder.py](package_builder.py) | Packages the macOS and Windows apps |
