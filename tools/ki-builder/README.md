# KI Builder

Build an N64 ROM from one folder on macOS, Windows x64 or Linux. The window
and [command line](../../docs/native-builder.md) in this checkout both offer
two methods. The published Beta 6 still uses Docker.

- **Native** is the default. Builder runs the platform launcher on your computer.
  On Mac, the packaged app and both CLIs use private copies of Python and
  FFmpeg for the ROM build. See the [requirements](../../docs/native-builder.md)
  for Mac setup and the Linux sandbox.
- **Docker** uses Docker Compose with Linux containers. Select it to use
  the existing container workflow or build the patched SummerCart64 menu.
  The app offers Docker setup only when you start a Docker build.

The window remembers your last choice. Pick a cartridge, choose your folder
and click **Build**. You can change methods without selecting your files again.
The CLI always defaults to Native. Add `--method docker` to use Docker for a run.
The GUI, packaged CLI and checkout CLI reuse the same [native tools](../../docs/native-builder.md#setup-and-reuse)
in `~/KI-Builder/build/ki-build-cache/`. Each CLI accepts `--cache DIR` for an isolated run.

## Download

**KI Builder 1.0.1 Beta 6** · [macOS](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.6/KI-Builder-macOS.zip) · [Windows x64](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.6/KI-Builder.exe) · [Release notes and checksums](https://github.com/laphlaw/killer-instinct/releases/tag/ki-builder-v1.0.1-beta.6)

1. Unzip and open **KI-Builder.app** (macOS) or run **KI-Builder.exe** (Windows).
   - **macOS Gatekeeper:** click **Done**, then **System Settings → Privacy & Security → Open Anyway**.
   - **Windows SmartScreen:** click **More info → Run anyway**.
2. Click **Install Docker** if prompted (use Linux containers on Windows).
3. Select **SummerCart64** or **EverDrive 64 v2.5**, click **Choose folder…**, and pick a folder containing `kinst.zip` and `kinst.chd` (or `kinst.raw`). Subfolders and ZIPs are scanned automatically.
4. Click **Build Killer Instinct**. Docker Desktop starts if needed, replaces matching filenames in the output folder, and opens the folder when done.

For the standalone Docker commands see [DOCKER.md](../../DOCKER.md).

## Using KI Builder

- **Choose folder…:** point at the same [asset folder](../../BUILD.md#make-the-assets) used for native builds. Detects KI v1.5d ROMs (zipped or loose), separate CHD/raw disk, and verified KI (2013) Ultra Combo / Combo Breaker clips by content (even renamed or zipped). Each clip is enabled independently; uncheck to omit, or add files and re-select the folder. KI2 stages and desktop music are skipped.
- **Optional Features:** toggle recognized [KI (2013) announcer](../../docs/content-packs.md) clips, or (SummerCart64 with Docker only) **Include patched SummerCart64 menu (v0.4.0)**.
- **Change Ultra 64 Release Year:** on by default (2025); uncheck for original 1995.
- **SD card install:** [SummerCart64](../../DOCKER.md#summercart64) · [EverDrive 64 v2.5](../../DOCKER.md#everdrive-64-v25).

## Which game does it build?

Starting with Beta 5, packaged apps check GitHub on startup for the highest stable game tag (`vX.Y.Z`). The header shows the Builder version; the Build button shows the selected game version (restart to re-check).

- On Build, verifies the source against the commit's Git file list and `version.mk`.
- If GitHub is unreachable, falls back to the last verified stable source in `~/KI-Builder/cache` (Docker tools and the optional SummerCart64 menu still need internet if not cached).
- Before the first stable game release, uses the packaging commit labeled as a preview. Launch with `--pinned` to force the packaging commit for testing.

The locally packaged app and CLI share the source cache and save ROMs under
`~/KI-Builder/output/`. Game v1.0.1 predates Native. After verifying that exact
commit, Native applies the [compatibility files](native_source.py) packaged
with Builder and creates a temporary source snapshot. Other releases use their
own build scripts. If they lack native support, select Docker. Docker always
uses the unmodified game release.

## Tested SummerCart64 compatibility

Tested on a physical N64 with SummerCart64 firmware **v2.20.2**:
- Stock **N64FlashcartMenu v0.4.0** hung after selecting the ROM.
- **v0.4.0 with [PR #526](https://github.com/n64brew/N64FlashcartMenu/pull/526)** launched normally.

If your game already launches, keep your current menu. Otherwise:
1. Choose **Docker** if the method selector is present, select **SummerCart64**, expand **Optional Features**, and check **Include patched SummerCart64 menu (v0.4.0)**.
2. Click **Build**. Builder downloads the [official v0.4.0 menu](https://github.com/n64brew/N64FlashcartMenu/releases/tag/V0.4.0), verifies size and SHA-256, and compiles the [patched `sc64menu.n64`](https://github.com/n64brew/N64FlashcartMenu/commit/1933f3efe74a3169b1cf3f5859ea22a97b84046c) beside `Killer-Instinct.z64`.
3. Power off the N64, back up the SD card's existing `sc64menu.n64`, and copy both output files to the SD root. (KI Builder never writes to your SD card or modifies cartridge firmware.)

## Run from source

Run `python3 tools/ki-builder/main.py` with Python 3.12+ and Tk on macOS or
Linux, or `py -3 tools/ki-builder/main.py` on Windows. The source UI writes
to `output/`. Native builds game code from Git HEAD. Docker builds the
checkout. To prepare a packaging environment on macOS or Linux, run

```sh
python3 -m venv build/builder-venv
source build/builder-venv/bin/activate
python3 -m pip install -r tools/ki-builder/requirements.txt
python3 tools/ki-builder/main.py
```

To package the UI and CLI locally on Linux or macOS, run
`python3 tools/ki-builder/package_builder.py` from that environment.
Use a clean commit, since packaging reads the compatibility files and game
identity from Git. Outputs in `build/builder/dist/` include `KI-Builder`
(`KI-Builder.app` on Mac) and the separate `ki-build` console executable.

## Windows x64 packaging

Package locally in PowerShell (64-bit Python 3.13) to produce `KI-Builder.exe` and `ki-build.exe` under `build/builder/dist/`.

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
| [builder.py](builder.py) | Stages selected inputs, runs Native or Docker and publishes completed files |
| [builder_cli.py](builder_cli.py) / [native_build.py](native_build.py) | CLI options, method selection and native pipeline |
| [game_releases.py](game_releases.py) | Stable game version discovery and offline fallback |
| [builder_source.py](builder_source.py) | Downloads and verifies pinned source |
| [docker_setup.py](docker_setup.py) / [docker_session.py](docker_session.py) | Docker install and startup |
| [announcer.py](announcer.py) | Validates optional voice clips |
| [build_progress.py](build_progress.py) | Parses build logs for progress |
| [package_builder.py](package_builder.py) | Packages the UI and CLI on each OS |
