# KI Builder

KI Builder is a Mac app that uses Docker Desktop to build an N64 ROM from
your arcade files. See the [setup and usage guide](../../README.md#ki-builder-window).

## Run from source

From the repository root, use Python 3.13 with Tk installed.

```sh
python3 -m venv build/builder-venv
source build/builder-venv/bin/activate
python3 -m pip install -r tools/ki-builder/requirements.txt
python3 tools/ki-builder/main.py
```

The source version uses your checkout and writes ROMs to `output/`.

## Package for macOS

Use a universal2 Python installation and the same virtual environment.
Package from a clean Git checkout so the app and its pinned source match.

```sh
python3 tests/tools/test_docker_builder.py
python3 tools/ki-builder/package_builder.py
```

The ZIP is written to `build/builder/dist/KI-Builder-macOS.zip`. The packaged
app downloads and verifies the source for the commit used at packaging time.
See the [packaging workflow](../../.github/workflows/rom-builder.yml) for verification steps.

## Source guide

- [main.py](main.py) launches the [window](builder_window.py).
- [builder.py](builder.py) stages inputs and runs the [Docker build script](../docker/build-n64.sh).
- [builder_source.py](builder_source.py) downloads and verifies the source.
- [docker_setup.py](docker_setup.py) and [docker_session.py](docker_session.py) handle Docker installation and startup.
- [announcer.py](announcer.py) checks optional voice clips.
- [build_progress.py](build_progress.py) translates build logs into progress updates.
- [package_builder.py](package_builder.py) packages the Mac app.
