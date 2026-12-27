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
Check out the pushed release tag in a clean working tree. The app downloads
and verifies the source for that exact commit. Run these steps on a Mac.

```sh
(
  set -e
  python3 tests/tools/test_docker_builder.py
  python3 tools/ki-builder/package_builder.py
  cd build/builder/dist
  verify=$(mktemp -d)
  ditto -x -k KI-Builder-macOS.zip "$verify"
  app="$verify/KI-Builder.app"
  lipo "$app/Contents/MacOS/KI-Builder" -verify_arch arm64 x86_64
  codesign --verify --deep --strict "$app"
  "$app/Contents/MacOS/KI-Builder" --check-package
  shasum -a 256 KI-Builder-macOS.zip > SHA256SUMS
)
```

After all checks pass, create a GitHub release for the same tag and attach
`KI-Builder-macOS.zip` and `SHA256SUMS` from `build/builder/dist/`.
Pushing a tag no longer packages the app or creates a draft release.

## Source guide

- [main.py](main.py) launches the [window](builder_window.py).
- [builder.py](builder.py) stages inputs and runs the [Docker build script](../docker/build-n64.sh).
- [builder_source.py](builder_source.py) downloads and verifies the source.
- [docker_setup.py](docker_setup.py) and [docker_session.py](docker_session.py) handle Docker installation and startup.
- [announcer.py](announcer.py) checks optional voice clips.
- [build_progress.py](build_progress.py) translates build logs into progress updates.
- [package_builder.py](package_builder.py) packages the Mac app.
