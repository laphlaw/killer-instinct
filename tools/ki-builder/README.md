# KI Builder

KI Builder uses Docker Desktop to build an N64 ROM from your arcade files
on macOS and Windows x64 (beta). See the [setup and usage guide](../../README.md#ki-builder-window).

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

[Download KI Builder 1.0.1 Beta 4 for Windows x64](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.4/KI-Builder.exe)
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

Follow the [release guide](../../RELEASING.md) to tag the game source,
package and verify the Mac app locally, and publish the ZIP and checksum.

## Source guide

- [main.py](main.py) launches the [window](builder_window.py).
- [builder.py](builder.py) stages inputs and runs the [Docker build script](../docker/build-n64.sh).
- [builder_source.py](builder_source.py) downloads and verifies the source.
- [docker_setup.py](docker_setup.py) and [docker_session.py](docker_session.py) handle Docker installation and startup.
- [announcer.py](announcer.py) checks optional voice clips.
- [build_progress.py](build_progress.py) translates build logs into progress updates.
- [package_builder.py](package_builder.py) packages the macOS and Windows apps.
