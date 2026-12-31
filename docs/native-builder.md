# KI Builder command line

## Build from a checkout

The [CLI](../ki-build) defaults to `--method native`. It detects the host and
prepares native tools on first use. The [UI](../tools/ki-builder/README.md#run-from-source)
offers the same build methods and cartridge options.
For Native, the launcher and input discovery run from the checkout. The game and helpers
come from a clean export of local Git HEAD, so uncommitted game changes are
ignored. The [released Builder](../tools/ki-builder/README.md) still resolves
the latest stable game and uses Docker.

From the repository root, try the following commands. The check is optional.

```sh
./ki-build --check
./ki-build --assets "/path/to/KI Assets"
```

To use Docker with the same assets and settings, run

```sh
./ki-build --method docker --assets "/path/to/KI Assets"
```

On Windows, use `.\ki-build.cmd --method docker --assets "C:\KI Assets"`.
The Docker method uses the checkout and requires Docker Compose with Linux
containers. The source CLI uses Python 3.12+ for Docker on Mac and Linux.
Windows bootstraps a private Python. `--method docker --check` checks the
Compose plugin without starting the engine. `--include-menu` adds the patched
SummerCart64 menu to a Docker build. Native supports `--setup` and `--offline`.
If a required tool download fails, retry or explicitly select Docker.

Both checkout CLI methods save to `build/native/` unless given `--output DIR`.
Locally packaged GUI and CLI builds resolve the latest stable game and save
to `~/KI-Builder/output/`. All native entry points, including the checkout
CLI, use the [same tool cache](#setup-and-reuse) by default.
The packaged native `--check` also retrieves and verifies the selected game
source. Use `--offline` to require cached source. The packaged CLI omits
support for developer overrides `--toolchain` and `--ares`.

Use the [same folder as Builder](../BUILD.md#make-the-assets). The default is
SummerCart64, the 2025 intro and each recognized KI 2013 recording.
After saving the ROM, `ki-build` prints its SHA-256 and the elapsed build time in hours,
minutes and seconds. This includes any downloads and setup performed by
that invocation. Separately installed prerequisites are outside the timer.

To compare native builds, use the same Git revision, input files, cartridge,
intro year and voice selection. Compare the printed SHA-256 of the whole
ROM. The GCC 16 builds use the same pinned SDK and optimization settings.
The CLI maps SDK paths in assertions to `sdk/` and uses double precision
with CPU optimizations disabled in both FFmpeg voice resampling passes.
These settings keep local paths and processor-specific rounding out of the ROM.

### Linux x86-64

Use the commands above from a normal Git checkout. This includes Steam Deck
in Desktop Mode. The host needs Bash, GNU coreutils and xargs, curl with
HTTPS support, bsdtar with Zstandard support and Bubblewrap (`bwrap`) with
unprivileged namespaces enabled. `--check` tests the launcher and namespace
support without fetching anything. No host Python, compiler, SDK, FFmpeg,
package installation or hardware virtualization is needed on SteamOS.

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

From a Git checkout in a short path without spaces, open PowerShell or
Command Prompt. The first command is optional. The second prepares the tools
and builds the ROM.

```powershell
.\ki-build.cmd --check
.\ki-build.cmd --assets "C:\KI Assets"
```

The [Windows launcher](../ki-build.cmd) uses 64-bit Windows PowerShell,
`curl.exe` and `tar.exe` from Windows. It does not require WSL, Docker,
administrator access, a system Python or a compiler installation.
`--check` checks those Windows prerequisites and the checkout without
downloading anything. The input and output folders can have spaces.
Keep the cache path short and free of spaces too.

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
Windows processes still have normal user access to the filesystem and
network. The Linux filesystem and network sandbox is Linux-specific.
Upstream packages can disappear or change, including the prerelease GCC
archive. A checksum mismatch stops setup. Keep a working cache for reuse.

To download and prepare the tools separately, then build offline with
the same checkout and cache, run

```powershell
.\ki-build.cmd --setup
.\ki-build.cmd --offline --assets "C:\KI Assets"
```

For developers who already configured native Python, MSYS2 UCRT64 and
an N64 compiler manually, `python ki-build --assets "C:\KI Assets" --toolchain DIR`
still uses that environment. The automatic Windows launcher rejects
`--toolchain` so its builds always use the verified compiler.

### Other host prerequisites

Keep the checkout, cache and compiler paths free of spaces. The assets
folder can contain spaces. Allow several GB for temporary compiler files.
Use chdman for a CHD. An extracted disk works without it.

- Macs need Apple Command Line Tools and Homebrew. The UI and interactive
  CLI offer to install missing Homebrew packages with your consent. To prepare
  manually, run `brew install pkgconf make gnu-sed texinfo lz4 zstd rom-tools`.
  Native builds use a [private Python 3.14.11](../tools/ki-builder/macos/bootstrap.sh).
  The launcher verifies the cached archive and extracts it into a temporary
  directory for each run. It ignores the caller's Python installation and packages.
  On first setup, it also [builds FFmpeg 8.0.1 and x264 r3222](../tools/ki-builder/macos/ffmpeg.sh)
  from verified sources and caches the executable for both voices and movies.
  An offline build requires these tools in the cache. If either is missing,
  run `./ki-build --setup` online first.
- On Apple Silicon the compiler
  recipe expects Make, GNU sed and Texinfo under the default Homebrew prefix
  (`brew install make gnu-sed texinfo`). It builds GCC 16.2.0, Binutils 2.45,
  Newlib 4.4.0 and the compiler's math libraries
  locally from [verified sources](../tools/ki-builder/toolchain/sources.txt).
- Linux ARM64 uses the [existing toolchain recipe](../tools/setup_n64.py) and its
  [host prerequisites](../platform/n64/setup.md#local-prerequisites).
  Use Python 3.12+ with venv and pip, Git, Bash, curl, tar, patch, shasum,
  GNU Make 4.3+, host C/C++ tools, LZ4, Zstandard and FFmpeg with libx264
  and mpeg1video. This path needs Linux testing.
- Intel Macs use the existing GCC 14 source recipe. This path is experimental
  and has not been tested on Intel hardware.

The standard `--toolchain DIR` option selects a prefix containing
`bin/mips64-elf-gcc`, G++ and Newlib 4.4.0. Use GCC 16.2.0 with Binutils
2.45 for cross-platform comparisons. GCC 14.2.0 with Binutils 2.44 remains
available for older installations and produces a different executable.
The CLI checks these versions. It ignores the developer SDK and local asset settings.

### Setup and reuse

To prepare everything before selecting any private files, then build offline, run

```sh
./ki-build --setup
./ki-build --offline --assets "/path/to/KI Assets" --target everdrive --year original
```

Setup downloads the [pinned libdragon and Tiny3D sources](../tools/ci/n64-sdk.txt)
and verifies the archives. It compiles libdragon and the ROM tools, verifies
the normalized library, downloads the pinned Python wheels and builds eight
[host programs and the compression library](../tools/ki-builder/native_helpers.py).
The ROM build compiles Tiny3D. The GUI and both CLIs keep native tools under
`~/KI-Builder/build/ki-build-cache/` on macOS and Linux, or
`%USERPROFILE%\KI-Builder\build\ki-build-cache\` on Windows. Compatible builds
reuse the compiler and SDK even across checkouts. Each completed step is
reusable after an interruption. Game-specific helpers still depend on the
exact source revision. The packaged game downloads remain in `~/KI-Builder/cache/`.

Run `--check` to see the selected tool cache. To use a separate cache, pass
`--cache DIR` on each CLI invocation. Earlier checkout caches stay in place.
Use `--cache build/ki-build-cache` from the checkout to keep using one.
Local receipts detect accidental changes. If a cache is damaged, choose a
fresh directory and repeat setup.

Each ROM uses a disposable workspace and installs the cached
wheels with the package index disabled. Only a finished ROM replaces the
corresponding output. Keep ROMs, work directories and logs private.

- `--target summercart|everdrive` writes `Killer-Instinct.z64` or `Killer-Instinct-ED-v2.5.z64` under `build/native/`. Change the directory with `--output DIR`. See [EverDrive save setup](../platform/n64/cartridges.md#save-on-an-everdrive-64-v25).
- `--voices auto|none|ultra-combo|combo-breaker|both` selects verified KI 2013 files. Auto uses each match independently. Explicit requests fail if any requested recording is missing. Omitted calls use arcade audio.
- `--year original|2025` selects the 1995 intro or generates the approved narration using arcade audio and the repository year clip.
- On hosts other than Linux x86-64, `--ares FILE` runs [report_size.py](../platform/n64/tools/report_size.py) with a [QA executable](../platform/n64/testing.md) before publishing. Without it the ROM layout checks still run, but boot memory is unverified. The size check is separate from a hardware installation receipt.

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

## Private Apple Silicon CLI with bundled compiler

Keep this prototype private pending redistribution review. From a prepared
CLI folder, run

```sh
./ki-build --assets "/path/to/KI Assets"
```

The first run downloads the [pinned libdragon and Tiny3D sources](../tools/ci/n64-sdk.txt)
directly from GitHub. It checks each archive's SHA-256 before extraction,
builds libdragon with the included N64 GCC, verifies the resulting library
and applies the port's patches. Tiny3D builds as part of the ROM. The default
is SummerCart64 with the 2025 intro and any recognized KI 2013 calls.
The ROM goes to the current directory unless you set `--output`.

To prepare the SDK separately and then build without network access, run

```sh
./ki-build --setup
./ki-build --offline --assets "/path/to/KI Assets" --target everdrive --year original
```

Use `--cache DIR` on both commands to change the default
`~/Library/Caches/ki-build`. Keep the CLI and cache paths free of spaces.
The SDK cache contains no game inputs. It links to tools in this CLI folder,
so moving the folder requires setup again. A failed first install leaves no
published SDK. A damaged cache stops the build. Choose another cache directory
to rebuild it. The local receipt detects accidental changes.

### Prepare this CLI as a developer

Use the developer prerequisites below and a Git commit containing the
first-run CLI. From the checkout, run

```sh
python3 tools/ki-builder/native_helpers.py
python3 tools/ki-builder/mac_bundle.py --bootstrap --output build/KI-CLI
./build/KI-CLI/ki-build --help
```

The assembler takes its game and CLI sources from Git HEAD. It still packages
Python, wheels, GCC, native SDK utilities, Make, FFmpeg, chdman, libraries
and KI helpers. It excludes the installed N64 SDK libraries and sources,
including the older SDK copy in the developer compiler's sysroot. Setup
uses macOS curl, install and patch. The SDK's native utilities are already
compiled, so setup only needs the N64 cross-compiler.

The first-run library must match the reference after
`mips64-elf-objcopy -D -g` removes debug paths and normalizes archive
metadata. The game recognizes that exact second hash for fast triangle
submission. Recheck both hashes against the same SDK when changing pins.
Source downloads can fail closed if GitHub regenerates the compressed
archives. Verify the revisions and contents before updating checksums.

## Offline Apple Silicon bundle

Use the `ki-build` file **inside the prepared folder**. Keep the entire folder
together in a path without spaces. This command writes the private ROM to the
current directory by default.

```sh
./build/KI-Mac/ki-build --assets "/path/to/KI Assets" --output build/my-rom
```

The launcher clears inherited settings and uses the bundled Python, NumPy,
SciPy, Pillow, GNU Make, FFmpeg, chdman, prebuilt helpers, sanitizer runtime,
compression libraries and N64 cross-toolchain. It copies a snapshot of the
game source into a disposable workspace under the system temporary directory.
It needs ordinary macOS system libraries, the shell and a short list of base
utilities linked under `bin/`. The SDK patches have already been applied.
The launcher does not install packages, consult Git or use the user's SDK.
The optional `--ares` check still needs an external QA build of Ares.

### Local verification

On Apple Silicon, a SummerCart64 build of `5d348c0` with both optional calls
and the 2025 intro ran under a macOS sandbox with networking disabled.
It denied reads from Homebrew, the installed Python framework, Xcode, the
developer SDK under the home directory, the checkout's helpers and its wheels.
The launcher used its own tools directory as PATH. The 259 DragonFS files
matched the earlier native ROM byte for byte. The program was 64 bytes smaller
with the neutral SDK paths. A separate headless Ares boot reported 41,528 bytes
free. This covers one Mac and one cartridge configuration.

### Prepare a private bundle

With the developer prerequisites below, a framework build of Python matching
the local wheels, Apple developer tools and the pinned SDK installed, run

```sh
python3 tools/ki-builder/native_helpers.py
python3 tools/ki-builder/mac_bundle.py --output build/KI-Mac
```

Choose a new destination for each preparation. The [assembler](../tools/ki-builder/mac_bundle.py)
uses the current Git commit, local wheels and installed tools. It relocates
the native libraries, signs changed files locally and checks their links.
It maps paths in game assertions to a fixed SDK prefix, so the executable
can differ from a checkout build. Keep this prototype private pending
redistribution review, signing and clean-machine testing.

### Manual preparation for the bundle prototypes

The bundle assemblers use the [developer SDK](../platform/n64/setup.md#local-prerequisites).
Before assembling either bundle, prepare its wheels and helpers. Repeat after
changing the commit, SDK or Python interpreter.

```sh
python3 -m pip download --only-binary=:all: -r tools/assets/requirements.txt -d build/native-wheels
python3 tools/ki-builder/native_helpers.py
```

For measured tool sizes, host compiler dependencies and the reduced SDK trial, see [What a standalone N64 builder needs](native-toolchain.md).

## Where the engine depends on private data

[build-n64.sh](../tools/docker/build-n64.sh) runs conversion, setup, Make and atomic publication inside a disposable container. [native_build.py](../tools/ki-builder/native_build.py) provides that isolation with a Git archive and an environment allowlist. [asset_folder.py](../tools/ki-builder/asset_folder.py) repacks nine identified chips and selects a disk by content. [setup.py](../tools/assets/setup.py) checks the extracted disk, generates the program and RAM snapshots, and drives asset and movie creation. Explicit voice mode prevents secondary discovery even when no clips were selected.

**Keep the entire current ELF private.** Stripping and compressing it preserves its loadable data. Removing DragonFS alone would miss the following inputs.

| Producer | Compiled consumers and separation work |
| --- | --- |
| [Arcade rules](../tools/assets/arcade.mk) and [core tables](../tools/assets/core_tables.mk) | Combat and command data enter `core/combat/combat.c` and `commands.c`. Fighter streams, hit effects and HUD tables enter renderers. Split type definitions from initialized data and audit constants folded into instructions. |
| [Playable assets](../platform/n64/tools/packaging/build_playable_assets.py) | The verified bundle includes VADPCM and log PCM tables, HUD spans, peaks, palette and Thunder glow data. The RSP assembly itself includes `storm_hud_peak_palette.inc`. Moving C arrays alone misses this path. |
| [Cartridge packer](../platform/n64/tools/packaging/cart64_fmv.py) | Packing fighter banks and gym pages also writes `cartridge_cinematics.h` and `gym_audio_blocks.h`. The [playable link](../platform/n64/mk/playable.mk) consumes those layout-dependent offsets via the game policy header and gym decoder. Generate binary indices together with the payloads. |
| [Opening rules](../platform/n64/mk/opening.mk) | Review linked code, logo modules, externs and the matching `.msym` separately. Include host helpers in the audit. The default developer [movie cache generation](../platform/n64/tools/build_movie_cache.py) compiles decoders against generated headers. The CLI loads validated timelines into prebuilt frame exporters. |

On a clean EverDrive build at `4328d955`, compiler dependency files confirmed that `combat.o`, `fighters.o` and `state.o` all read the cartridge cinematics header. They also exposed CPU AI, attract overlays, records UI, ending and victory audio dependencies. Running `mips64-elf-nm -S --size-sort` on the private ELF showed read-only symbols including `hit_defs`, `ki_fighter_groups`, `ki_hud_press_start` and `gym_blocks`. These are starting points for an audit. A dependency alone does not establish which bytes survived optimization.

The two optional calls already cross a useful boundary. [announcer.py](../tools/ki-builder/announcer.py) rechecks hashes, limits decoded duration and emits mono 31,250 Hz WAVs. The cartridge packer applies −8.25 dB for Ultra Combo and −9.25 dB for Combo Breaker, then writes 15,625 Hz IMA ADPCM in 256-byte blocks, at most 32 KiB per file. [Playback](../platform/n64/src/audio/ultra64_voice.c) checks each path independently. The optional 2025 voice is a different asset, `ultra64-voice.ulaw`. The playable manifest accepts both narration variants.

## Distribution gates

1. Start with one generated table such as the gym block directory. Specify a versioned big-endian layout with counts, bounds and alignment. Compare every decoded entry against the private reference. Measure resident memory and DMA cost before moving larger tables. Avoid a second resident copy.
2. Build engine and host tools in an empty, asset-denied workspace. Audit compiler dependencies, assembly includes, link maps, initialized sections, embedded resources, symbols and paths. Require reproducible engine bytes independent of private inputs. A matching hash across voice options alone cannot establish this. Package only reviewed files and check redistribution terms for tools and bundled media.
3. Replace build-time compiler invocations with audited host binaries accepting data. Bundle a private runtime, dependencies, codecs, CHD reader, compression libraries and SDK packaging utilities per OS. Windows still needs replacements for POSIX Make, symlinks and shell assumptions. Give the CLI and GUI one pipeline with a matched engine and asset format version.
4. Preserve [final assembly](../platform/n64/tools/packaging/pack_game_rom.py), including 256-byte alignment, the empty 4 KiB page at 0x03800000, the 0x03FE0000 byte ceiling and EverDrive Q7 header. Check the exact output in Ares against the 28 KiB boot heap floor and compare gameplay and media against the reference before distribution.
