# KI Builder development

To build a ROM, see the [N64 build guide](../N64.md). These notes cover the Builder itself.

## Packaging

Run from the repository root at a clean commit. Packaging uses Git HEAD for
the game identity and compatibility files. For public downloads follow
[Releasing](../RELEASING.md#publishing-a-builder-update), including local
verification on the release commit.

### macOS and Linux

Use universal2 Python 3.13 with Tk on macOS or Python 3.13 with Tk on Linux.

```sh
python3 -m venv build/builder-venv
source build/builder-venv/bin/activate
python3 -m pip install -r tools/ki-builder/requirements.txt
python3 tools/ki-builder/package_builder.py
```

Find `KI-Builder-CLI` and the app (`KI-Builder-UI.app` on macOS or
`KI-Builder-UI` on Linux) in `build/builder/dist/`. The generated
`KI-Builder-macOS.zip` includes both. Follow the [release steps](../RELEASING.md#build-and-verify-the-mac-app-and-cli)
to verify the archive.

### Windows x64

Package locally in PowerShell (64-bit Python 3.13) to produce `KI-Builder-UI.exe` and `KI-Builder-CLI.exe` under `build/builder/dist/`.

```powershell
py -3.13 -m venv build/builder-venv
build/builder-venv/Scripts/python.exe -m pip install -r tools/ki-builder/requirements.txt
build/builder-venv/Scripts/python.exe tools/ki-builder/package_builder.py
```

## Game source selection

Starting with Beta 5, packaged apps check GitHub on startup for the highest stable game tag (`vX.Y.Z`). The header shows the Builder version. The Build button shows the selected game version (restart to re-check).

- On Build, verifies the source against the commit's Git file list and `version.mk`.
- If GitHub is unreachable, falls back to the last verified stable source in `~/KI-Builder/cache` (Docker tools and the optional SummerCart64 menu still need internet if not cached).
- Before the first stable game release, uses the packaging commit labeled as a preview. Launch with `--pinned` to force the packaging commit for testing.

The locally packaged app and CLI share the source cache and save ROMs under
`~/KI-Builder/output/`. Game v1.0.1 predates Native. After verifying that exact
commit, Native applies the [compatibility files](../tools/ki-builder/native_source.py) packaged
with Builder and creates a temporary source snapshot. For the exact v1.0.2
commit, Builder supplies only the native launcher files so the menu can build
without changing gameplay or the game SDK. Other releases use their
own build scripts. If they lack native support, select Docker. Docker always
uses the unmodified game release.

### Native SummerCart64 menu

With `--include-menu`, [the fetch script](../tools/ki-builder/menu/fetch.sh)
caches the pinned source, submodules and official v0.4.0 menu. Linux runs
this step before entering the network sandbox and mounts the cache read-only.
[The menu builder](../tools/ki-builder/native_menu.py) verifies the code and
downloads, extracts the official filesystem and compiles PR #526 with the
native N64 compiler and a separate temporary SDK. The ROM and `sc64menu.n64`
are published together. No menu files are required for a normal ROM build.

## Source guide

| File | Role |
| --- | --- |
| [main.py](../tools/ki-builder/main.py) / [builder_window.py](../tools/ki-builder/builder_window.py) | Entry point and Tk UI |
| [asset_folder.py](../tools/ki-builder/asset_folder.py) | Single-folder ROM/disk/audio scanner |
| [builder.py](../tools/ki-builder/builder.py) | Stages selected inputs, runs Native or Docker and publishes completed files |
| [builder_cli.py](../tools/ki-builder/builder_cli.py) / [native_build.py](../tools/ki-builder/native_build.py) | CLI options, method selection and native pipeline |
| [game_releases.py](../tools/ki-builder/game_releases.py) | Stable game version discovery and offline fallback |
| [builder_source.py](../tools/ki-builder/builder_source.py) | Downloads and verifies pinned source |
| [docker_setup.py](../tools/ki-builder/docker_setup.py) / [docker_session.py](../tools/ki-builder/docker_session.py) | Docker install and startup |
| [announcer.py](../tools/ki-builder/announcer.py) | Validates optional voice clips |
| [build_progress.py](../tools/ki-builder/build_progress.py) | Parses build logs for progress |
| [package_builder.py](../tools/ki-builder/package_builder.py) | Packages the UI and CLI on each OS |

## Native tools

Setup downloads the [pinned libdragon and Tiny3D sources](../tools/ci/n64-sdk.txt)
and verifies the archives. It compiles libdragon and the ROM tools, verifies
the normalized library, downloads the pinned Python wheels and builds eight
[host programs and the compression library](../tools/ki-builder/native_helpers.py).
The ROM build compiles Tiny3D.

To compare native builds, use the same Git revision, input files, cartridge,
intro year and voice selection. Compare the printed SHA-256 of the whole
ROM. The GCC 16 builds use the same pinned SDK and optimization settings.
The CLI maps SDK paths in assertions to `sdk/` and uses double precision
with CPU optimizations disabled in both FFmpeg voice resampling passes.
These settings keep local paths and processor-specific rounding out of the ROM.

### Linux x86-64

On first use the launcher downloads about 404 MiB to a private cache.
Allow several GB on a Linux filesystem that supports hard links, symlinks
and executables. Every run checks the downloads against the
[SHA-256 lock](../tools/ki-builder/linux/downloads.lock) before extracting
the packages into a disposable directory. No package installation scripts
run. The SDK and KI helper caches are specific to the lock.

The build runs without network access, with a clean environment and a
private filesystem. The checkout and selected input directory are read-only
inside it. The launcher masks the checkout's build directory with a fresh
workspace. Only the cache and finished ROM persist. The Linux CLI rejects
`--toolchain` and `--ares` because those options run host executables.
Use separate QA for Ares.

- The precompiled RealityDevKit cross-compiler is GCC 16.2.0 with Binutils
  2.45 and Newlib 4.4.0. The upstream prerelease URL can change. A digest
  mismatch stops setup. Keep verified downloads for offline reuse.
- The game keeps the [same libdragon and Tiny3D revisions](../tools/ci/n64-sdk.txt).
  The compiled libdragon archive has its own reference hash for GCC 16.
  The Make invocation uses `-Os` for `movie_zstd.o` to stay above the boot
  heap floor. The normal game profile and Docker compiler stay unchanged.
- Ubuntu 26.04 amd64 supplies the host tools and shared libraries, including
  Python 3.14, FFmpeg 8.0.1, x264 revision 3222 and chdman. The `pool/`
  entries come from the `resolute` main and universe package indexes at
  `archive.ubuntu.com/ubuntu`. The three PyPI wheels match the
  [asset requirements](../tools/assets/requirements.txt). Existing validation,
  including movie hashes, still runs.

### Windows x86-64

The first run downloads about 575 MiB. Allow several GB for extraction,
the SDK and temporary game files. The [download list](../tools/ki-builder/windows/downloads.lock)
pins SHA-256 hashes for Python, the three Python wheels, MSYS2, Git, Make,
the UCRT64 host compiler, FFmpeg, chdman, compression libraries, the
RealityDevKit N64 compiler and the two SDK source archives. The host
compiler builds the helper programs. Precompiled N64 GCC 16.2.0 builds
the pinned libdragon, Tiny3D and game. The launcher keeps MSYS Make first
and selects the reference LZ4 and Zstandard DLLs for ROM packing.

The launcher checks downloads on every invocation, uses a private tool
search path and leaves installed software and persistent settings alone.
If the checkout or cache path contains spaces, the launcher builds in a
private temporary directory under `%ProgramData%`. A temporary directory
junction gives Make a path without spaces to the same cache.
Windows processes still have normal user access to the filesystem and
network. The Linux filesystem and network sandbox is Linux-specific.
Upstream packages can disappear or change, including the prerelease GCC
archive. A checksum mismatch stops setup. Keep a working cache for reuse.

For developers who already configured native Python, MSYS2 UCRT64 and
an N64 compiler manually, `python ki-build --assets "C:\KI Assets" --toolchain DIR`
still uses that environment. The automatic Windows launcher rejects
`--toolchain` so its builds always use the verified compiler.

### macOS

Intel Macs use the experimental GCC 14 source recipe. On Apple Silicon, the launcher builds GCC 16 from source.

Native builds use a [private Python 3.14.11](../tools/ki-builder/macos/bootstrap.sh).
The launcher verifies the cached archive and extracts it into a temporary
directory for each run. It ignores the caller's Python installation and packages.
On first setup, it also [builds FFmpeg 8.0.1 and x264 r3222](../tools/ki-builder/macos/ffmpeg.sh)
from verified sources and caches the executable for both voices and movies.
An offline build requires these tools in the cache. If either is missing,
run `./ki-build --setup` online first.

On Apple Silicon the compiler
recipe expects Make, GNU sed and Texinfo under the default Homebrew prefix
(`brew install make gnu-sed texinfo`). It builds GCC 16.2.0, Binutils 2.45,
Newlib 4.4.0 and the compiler's math libraries
locally from [verified sources](../tools/ki-builder/toolchain/sources.txt).
Reformatting `package.py` or changing the spacing between fields in `sources.txt`
preserves the compiler cache. Changes to the Python logic, source pins, or
either shell script (`build.sh` and `smoke.sh`) trigger a fresh build.

### Developer overrides

The standard `--toolchain DIR` option selects a prefix containing
`bin/mips64-elf-gcc`, G++ and Newlib 4.4.0. Use GCC 16.2.0 with Binutils
2.45 for cross-platform comparisons. GCC 14.2.0 with Binutils 2.44 remains
available for older installations and produces a different executable.
The CLI checks these versions. It ignores the developer SDK and local asset settings.

These overrides apply to the native CLI in a checkout. The packaged CLI,
the automatic Windows launcher and the isolated Linux x86-64 launcher
do not accept `--toolchain` or `--ares`. On supported hosts `--ares FILE`
runs [report_size.py](../platform/n64/tools/report_size.py) with an
[Ares QA executable](../platform/n64/testing.md) before publishing the ROM.
Without it the ROM layout checks still run, but boot memory is unverified.
The size check is separate from a hardware installation receipt.

## Previous build measurements

These are individual test runs at different revisions. For the early
bundling experiments see [the toolchain study](native-toolchain.md).

### Checkout verification on Windows x86-64

On a Windows 10 PC the launcher built SummerCart64 with both KI 2013 calls
and the 2025 intro in 17 minutes 26 seconds from an empty cache. The test
started with only Windows system directories on PATH and invalid Python,
compiler, SDK and FFmpeg overrides. A separate offline setup reused the
verified tools in 32 seconds.

The 66,961,408-byte ROM matched the previous Apple Silicon and Steam Deck
GCC 16 builds of the same game. The matching ROM had 38,360 bytes of boot
heap in headless Ares. This test covers one PC and excludes EverDrive and
physical hardware.

### Checkout verification on Steam Deck

The Linux x86-64 launcher built game commit `2f55ddb` from an empty cache
in 7 minutes 47 seconds on one Steam Deck. The test set the host tool
search path, Python settings, compiler and FFmpeg overrides to nonexistent
locations. It used SummerCart64, both KI 2013 calls and the 2025 intro.
All 259 DragonFS files matched the earlier GCC 16 reference build.
The executable differed, so the whole ROM has a different hash.
An offline setup reused the 449 MiB cache.

The 66,961,408-byte ROM had 16,384 bytes free below the menu. Headless
Ares reported 38,280 bytes free at boot, 9,608 above the floor and 3,928
below the project baseline. This test excludes EverDrive and physical
cartridge verification.

### Checkout verification on Apple Silicon

Starting with an empty project cache, setup took about 7 minutes 45 seconds
on one developer Mac with the host prerequisites installed. The offline
SummerCart64 build took about 4 minutes 7 seconds, including a headless
Ares boot. It used game commit `2f55ddb`, both calls and the 2025 intro.
The build had no access to the developer SDK, previous bundles or old game
outputs. All 259 DragonFS files matched the earlier Mac CLI build.

The ROM had 16,384 bytes free below the menu. Ares reported 31,024 bytes
free at boot, 2,352 above the floor. The rebuilt Newlib linked larger
formatted I/O functions than the earlier kit. That game commit also uses
the standard rooftop renderer with the normalized SDK archive. Recheck
the heap after changing compiler recipes or enabling the fast path.
This verifies one boot, without gameplay or cartridge testing.
