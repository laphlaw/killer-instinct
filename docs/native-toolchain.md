# What a standalone N64 builder needs

This document records early experiments, including private bundles that contain
a compiler. For current instructions see [the N64 build guide](../N64.md) or
[Builder development](builder-development.md). The [redistribution audit](mac-bundle-license-audit.md)
covers the private Mac bundle.

This is a feasibility study of the native prototype on Apple Silicon at game commit `4328d955`. The goal is a user who can supply arcade files but cannot run a VM. Keep the supported Docker path while proving a native package on a machine without developer tools.

**Keep the MIPS compiler for now.** It lets the existing game consume private tables exactly as it does today. Focus first on removing the need for a user-installed compiler on the host computer. That work does not require changing the N64 memory layout.

## Result

A SummerCart64 build with both announcer calls and 2025 narration produced a 66,945,024-byte ROM. With the reduced SDK at a longer path, headless Ares reported 41,400 bytes free at boot, above the 28,672-byte floor. The prior native reference had 41,464 bytes free.

Two absolute filenames from libdragon, `audio.c` and `rdpq.h`, survived in the linked read-only section. Mapping the relocated SDK prefix back to the reference prefix with `-fmacro-prefix-map` removed the 64-byte increase. The entire ROM then matched the previously Ares-tested native reference byte for byte. For distribution, map the SDK to a fixed neutral prefix, inspect the result for local paths and recheck size and boot. Never bake the reference machine's path into a package.

This trial used the existing host compilation steps. The helper experiments below were independent comparisons. The reduced kit was tested on one target, without a Docker comparison, gameplay checks or physical hardware.

## Measured footprint

These measurements cover individual components on this Mac. Total installer size remains unknown. The toolchain was already installed. No compiler bootstrap, dependency downloads or SDK source checkouts were needed during ROM generation.

| Component | Measurement | What to carry forward |
| --- | ---: | --- |
| Reduced N64 tools, headers, libraries and source | 132.1 MiB of files, about 45.5 MiB as gzip tar | Relocated subset of the pinned SDK and GCC 14.2.0. The installed directories together occupied about 669 MiB on disk, including full source trees. |
| Extra libraries for the cross compiler | 2.6 MiB | ISL, MPC, MPFR and GMP. The local compiler has absolute Homebrew library references. |
| FFmpeg | 28.3 MiB including 14 external libraries | Keep the tested encoder behavior, particularly libx264, MPEG-1 and IMA ADPCM. Recheck movie hashes for any slimmer build. |
| chdman | 4.5 MiB including five external libraries | Needed for CHD input. A validated raw disk skips this step. |
| GNU Make | 0.24 MiB | Keep the build graph for now. Replacing Make does not remove the compilers. |
| Python packages | About 29 MiB of wheels, 159 MiB installed including pip and caches | NumPy, SciPy and Pillow. The virtual environment points to the Mac's Python 3.14 interpreter, which is extra. Pillow is used for fighter previews. SciPy also processes game audio when narration is off. |

Sizes for native programs include recursively resolved absolute Homebrew dependencies from `otool -L`, excluding system frameworks. Counts overlap if a library is shared. Also account for standalone LZ4 and Zstandard, the Python runtime, host tools, source, GUI and temporary disk space. A small binary copied from Homebrew can still require a large set of libraries at its original install paths. Audit redistribution terms, notices, signing and relocation before shipping anything.

## What ran on the Mac

The [Docker tools image](../tools/docker/Toolchain.Dockerfile) already separates building the compiler from using it. The native experiment used the same distinction. A clean source archive, preinstalled local wheels, prepared SDK patches and explicit compression library paths replaced several setup steps. Git, tar, patch and Homebrew's command were absent from the ROM phase's search path. The Python environment included pip, but setup found the matching requirements stamp and skipped installation. The regular prototype still uses the original setup steps.

The experiment used a fresh home directory and a restricted PATH with logging wrappers. Absolute paths, dynamic library lookups, compiler subprocesses and macOS tools can bypass that trace. It did use installed Apple compiler tools, Python and Homebrew libraries. This is not a clean-machine installation test.

### Contents of the reduced kit

The trial established a working subset. Further trimming may be possible. Start from the [pinned SDK sources](../tools/ci/n64-sdk.txt) and the matching local installation.

- Keep the SDK include and MIPS target trees and nine SDK executables — `mkasset`, `mkdfs`, `n64dso`, `n64dso-extern`, `n64dso-msym`, `n64elfcompress`, `n64sym`, `n64tool` and `ed64romconfig`.
- Copy the GCC library and compiler support directories and the target headers and libraries. Skip little-endian and soft-float variants, compiler development plugins, `lto1` and install tools. Keep target `as` and `ld` and the prefixed tools `gcc g++ as ld objcopy objdump nm size strip readelf addr2line ar gcc-ar ranlib`. Check the relocated compiler's include and library search paths.
- Limit libdragon source to `src`, `include` and `tools/common`. Tiny3D uses its Makefile and `src`. Apply the existing Tiny3D and MPEG-1 patches when preparing the kit. The scratch Makefiles skipped the first patch and copied the already patched MPEG header. Compression lookup pointed directly at staged libraries.
- Keep Python, GNU Make, a POSIX shell and the utilities used by recipes. Observed commands included `awk cmp cp grep mkdir mktemp mv rm touch tr uname`. Keep a SHA-256 implementation too. The first attempt missed `shasum`. The [game profile](../platform/n64/mk/profiles/game.mk) silently selected the fallback triangle implementation after a Make warning. Fail explicitly if the hash cannot be computed. The missing cross `readelf` then stopped the module symbol step. Both were restored before rebuilding in an empty game output directory with the same fresh assets.

### Host programs we can prepare ahead of time

The following checks used a separate source extraction with no generated headers or arcade inputs at compile time. Private data was supplied only when running the checks. The production game and reference assertions were unchanged.

| Helper | Evidence |
| --- | --- |
| [DCS narration renderer](../tools/assets/make_ultra64_2025.py) | A separate C++17 build produced identical PCM for 200,000 samples of the intro cue. |
| [DCS stream extractor](../platform/n64/tools/packaging/build_playable_assets.py) | Built the C++20 helper with the existing decoder hooks. Its output matched all 136 window streams and the seven-stream frame trace byte for byte. |
| SDK LZ4 compressor | Compiled libdragon's `tools/common/lz4_compress.c` once as a Mac library. Its 32 KiB window compression of the stage 8 fall buffer matched the freshly compiled library. Keep this distinct from general-purpose LZ4. |
| [Movie frames](../platform/n64/tools/build_movie_cache.py) and [stage falls](../platform/n64/tools/build_fall_cache.py) | In a scratch copy, compiled the frame decoder without the two trailing victory sound event functions and their generated include. Compared raw big-endian output to the full decoder. Both stage 8 and 9 buffers, 514 versus frames, 624 victory frames and 55 Eyedol victory frames matched exactly. |

The unmodified host binaries contain `ki_victory_audio`, confirmed with `nm`. Do not distribute them from a private build. The frame-only trial changed just the code linked into host helpers. Keep the gameplay functions intact. The fall exporter currently uses address and undefined behavior sanitizers, which also need runtime support.

### Shadow calibration

N64 builds now use the [checked-in numeric profile](../platform/n64/assets/shadow_trail_profile.h).
Only the [developer calibration commands](../platform/n64/renderer.md#shadow-trail-calibration)
compile the 13 host C sources and simulate fights. Keep the resulting executable private.
It contains generated combat, fighter and script tables.

The file is small, but its contents matter. The [profiler](../platform/n64/tools/shadow_trails/profile.c) records the character, animation group and frame of each afterimage. The [Python selector](../platform/n64/tools/shadow_trails/build_profile.py) compares pixel error and draw cost before encoding the chosen trails.

- The two arrays contain 3,490 bytes before alignment. Neither contains pixels, sound, input recordings or the measured pixel errors.
- The index stores 202 distinct pose keys plus an end marker. Each key has eight bits each for group and frame and four for character. The records store keep masks and indices of the remaining poses in order. Decoding these two arrays recovered all 505 selected pose sequences and their masks exactly. The table preserves arcade-derived animation references even though it contains no artwork.
- The 14 calibration fights scored 835 ticks across 659 distinct sequences. A rule using only trail length would disagree with the selector on at least 572 ticks. Even allowing a different rule per fighter and pattern of repeated poses leaves at least 279 disagreements. These are best-case counts obtained by choosing the most frequent mask for each input class, including the full trail where the selector made no entry. They measure lookup decisions before the separate Ultra override, not perceived quality or FPS.
- With assets prepared on this Mac, a single four-job rebuild took about one second to compile the profiler and another 0.9 seconds to generate the table. An unchanged Make invocation took about 0.05 seconds. The packaging cost of requiring a host C compiler is more important than those timings.

### Prebuilt attract and ending decoders

A separate Apple Silicon experiment at `5716c85` compiled both helpers from
a Git export without local generated game headers. The experiment used the
drivers from [build_movie_cache.py](../platform/n64/tools/build_movie_cache.py)
and the shared draw and timeline functions. It excluded the two victory sound
functions from the host movie decoder. The gameplay sources were unchanged.

| Helper | Private metadata supplied at runtime | Result against the original decoder |
| --- | --- | --- |
| Attract | 512 bytes for 16 scenes with eight fields each | All 1,536 clean frames and the scene log matched byte for byte. |
| Endings and bosses | 1,980 bytes for 38 scenes with eleven fields each and eleven seven-word character routes | All 3,369 clean frames and the scene log matched byte for byte. A second comparison of every composed frame also matched, including 1,255 frames with visible text changes. |

The movie cache calls `ki_attract_media_draw` without the biography overlay
or sound events. Omitting those separate functions removed the need for
overlay strings and event tables. The tracked Ultra 64 timing header remains
part of the decoder. Endings already read text from the movie input and draw
it using the selection art and UI files. Only the clean canvas enters the cache.

The probe read scene fields from the existing private inventories produced by
[attract extraction](../tools/assets/build_attract_movies.py) and
[ending extraction](../tools/assets/build_ending_movies.py). It checked movie
hashes against those inventories, then passed little-endian 32-bit words in
header order to the helpers through standard input. Both helpers rejected
truncated and trailing data. The scene arrays occupied uninitialized storage
and both executables linked only to libSystem. They ran with an empty tool
search path. This tests the decoder boundary on macOS. It does not exercise
a full compiler-free build, cache compression, or Windows and Linux packaging.

The native CLI now uses `KI_FRAME_EXPORT` when preparing the host binaries.
It passes the same inventories through [the movie cache builder](../platform/n64/tools/build_movie_cache.py).
For the supported arcade revision, each SHA-256 pin covers the movie digest and
every serialized timeline word together. A changed movie, placement, timing
or route requires review. The helper checks the record length before drawing.
The existing catalog and lossless round-trip checks still run. The default
developer and Docker paths keep their original private decoder builds.

The [helper manifest](../tools/ki-builder/native_helpers.py) records the Git
commit, host platform and architecture, C compiler version and hashes for the
programs, library and SDK compressor inputs. This replaces compiler discovery
during the native ROM build. It also means a new commit requires a fresh set
of helpers, even for documentation-only changes.

## Packaging decision

Keep the existing game link and packer. Prepare reviewed host helpers and the patched SDK once per supported platform, then generate all private data and compile the N64 executable locally. Run the same CLI from the GUI. Keep Ares for developer verification. It is unnecessary for ordinary ROM assembly.

The private bundle trial covered one Mac. The current Builder instead prepares
tools on each host. See [native tool setup and platform tests](builder-development.md#native-tools)
for Windows, Linux and macOS. The following prototype instructions apply only to the private bundles.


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

## Checks for a future precompiled engine

1. Start with one generated table such as the gym block directory. Specify a versioned big-endian layout with counts, bounds and alignment. Compare every decoded entry against the private reference. Measure resident memory and DMA cost before moving larger tables. Avoid a second resident copy.
2. Build engine and host tools in an empty, asset-denied workspace. Audit compiler dependencies, assembly includes, link maps, initialized sections, embedded resources, symbols and paths. Require reproducible engine bytes independent of private inputs. A matching hash across voice options alone cannot establish this. Package only reviewed files and check redistribution terms for tools and bundled media.
3. Replace build-time compiler invocations with audited host binaries accepting data. Bundle a private runtime, dependencies, codecs, CHD reader, compression libraries and SDK packaging utilities per OS. Windows still needs replacements for POSIX Make, symlinks and shell assumptions. Give the CLI and GUI one pipeline with a matched engine and asset format version.
4. Preserve [final assembly](../platform/n64/tools/packaging/pack_game_rom.py), including 256-byte alignment, the empty 4 KiB page at 0x03800000, the 0x03FE0000 byte ceiling and EverDrive Q7 header. Check the exact output in Ares against the 28 KiB boot heap floor and compare gameplay and media against the reference before distribution.
