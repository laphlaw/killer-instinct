# KI Builder

KI Builder uses Docker Desktop to build an N64 ROM from your arcade files
on macOS and Windows x64 (beta). See the [setup and usage guide](../../README.md#ki-builder-window).

## Choose an asset folder

Use **Choose folder…** to point Builder at the same [asset folder](../../BUILD.md#make-the-assets)
as native builds. The scan recognizes KI v1.5d ROMs in ZIPs or loose files,
a separate CHD or raw disk, and the exact KI 2013 Ultra Combo and Combo Breaker
recordings, even when renamed or zipped. Each recognized call is enabled
independently. Uncheck either to omit it. Missing or unrecognized recordings
leave the corresponding checkbox disabled. Select the folder again after adding files.
Choosing another folder replaces the previous scan.

Only the nine KI ROMs, the disk and enabled clips are staged for Docker.
The N64 targets skip KI2 stages and desktop music.

## Which game does it build?

Starting with Beta 5, packaged apps check GitHub on startup for the highest
stable game version tagged `vX.Y.Z`. The header shows the Builder version.
The Build button shows the game version selected for this session. Restart
Builder to check again.

On Build, the app checks the source against the selected commit’s Git file list
and checks the game version before running Docker. If GitHub is unreachable,
Builder can reuse the last verified stable source in `~/KI-Builder/cache`.
Docker may still need internet access for tools, and the optional SummerCart64
menu needs a download. Before the first stable game release, Builder labels its
packaging commit as a preview. For testing, launch the packaged executable
with `--pinned` to use that exact commit.

## Run from source

From the repository root, use Python 3.13 with Tk installed.

```sh
python3 -m venv build/builder-venv
source build/builder-venv/bin/activate
python3 -m pip install -r tools/ki-builder/requirements.txt
python3 tools/ki-builder/main.py
```

The source version uses your checkout and writes ROMs to `output/`.

For SummerCart64 only, **Optional Features → Include patched SummerCart64 menu
(v0.4.0)** downloads the official `sc64menu.n64` when you click **Build**.
Builder checks the file size and SHA-256 before using it. A separate
Docker build compiles the [menu fix](https://github.com/n64brew/N64FlashcartMenu/pull/526)
using the verified file's assets. Its build context contains only the menu
filesystem. The patched `sc64menu.n64` appears beside the game after a successful
build. See [installation and backup instructions](../../README.md#tested-summercart64-compatibility).

## Windows x64 beta

[Download KI Builder 1.0.1 Beta 5 for Windows x64](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.5/KI-Builder.exe)
and open `KI-Builder.exe`. Use Docker Desktop with Linux containers.
The app uses the same AMD64 tools as an Intel Mac.

To package locally in PowerShell with 64-bit Python 3.13, run

```powershell
py -3.13 -m venv build/builder-venv
build/builder-venv/Scripts/python.exe -m pip install -r tools/ki-builder/requirements.txt
build/builder-venv/Scripts/python.exe tools/ki-builder/package_builder.py
```

The executable is written to `build/builder/dist/KI-Builder.exe`.

## Package for macOS

Follow the [release guide](../../RELEASING.md) to tag the Builder,
package and verify the Mac app locally, and publish the ZIP and checksum.

## Source guide

- [main.py](main.py) launches the [window](builder_window.py).
- [builder.py](builder.py) stages inputs and runs the [Docker build script](../docker/build-n64.sh).
- [game_releases.py](game_releases.py) selects stable game releases and offline fallbacks.
- [builder_source.py](builder_source.py) downloads and verifies the source.
- [docker_setup.py](docker_setup.py) and [docker_session.py](docker_session.py) handle Docker installation and startup.
- [announcer.py](announcer.py) checks optional voice clips.
- [build_progress.py](build_progress.py) translates build logs into progress updates.
- [package_builder.py](package_builder.py) packages the macOS and Windows apps.
