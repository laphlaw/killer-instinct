# Docker-free N64 builder prototype

The [CLI](../ki-build) builds the game at local Git HEAD on macOS. It ignores uncommitted game changes. The launcher, input discovery and voice conversion run from the checkout. The [released Builder](../tools/ki-builder/README.md) still resolves the latest stable game and uses Docker.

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

## Build from a checkout

Use a checkout without spaces in its path. This prototype still needs the [native prerequisites and SDK](../platform/n64/setup.md#local-prerequisites), including Python, GNU Make, Git, tar, FFmpeg, LZ4 and Zstandard. Install chdman for CHDs. Prepare the pinned wheels once for the Python and Mac running the build.
The developer preparing the helpers needs a C and C++ compiler. Run the
preparation command again after switching Git commits or changing the SDK.

```sh
python3 -m pip download --only-binary=:all: -r tools/assets/requirements.txt -d build/native-wheels
python3 tools/ki-builder/native_helpers.py
./ki-build --assets "/path/to/KI Assets"
```

The [helper preparation script](../tools/ki-builder/native_helpers.py) compiles
eight programs and the SDK compression library in a clean export of HEAD.
It does not take arcade files. Keep `build/native-helpers/` private. The CLI
copies the expected files into each workspace and verifies their hashes,
commit, architecture and SDK compression sources before use. A failed check
stops the build. The checks detect accidental mismatches and do not authenticate
downloaded packages.

ROM assembly uses the N64 cross-compiler and the prebuilt host tools. The checkout uses the installed AddressSanitizer runtime for the fall exporter.
The offline bundle includes a private copy. This prototype has not been tested on a Mac without those tools.

After preparation, builds use local wheels with the package index disabled. Use the [same folder as Builder](../BUILD.md#make-the-assets). The default is SummerCart64, both recognized calls if available, and 2025 narration.

```sh
./ki-build --assets "/path/to/KI Assets" --target everdrive --voices combo-breaker --year original
```

- `--target summercart|everdrive` writes `Killer-Instinct.z64` or `Killer-Instinct-ED-v2.5.z64` under `build/native/`. Change the directory with `--output DIR`. See [EverDrive save setup](../platform/n64/cartridges.md#save-on-an-everdrive-64-v25).
- `--voices auto|none|ultra-combo|combo-breaker|both` selects verified KI 2013 files. Auto uses each match independently. Explicit requests fail if any requested recording is missing. Omitted calls use arcade audio.
- `--year original|2025` selects the 1995 intro or generates the approved narration using arcade audio and the repository year clip.
- `--ares FILE` runs [report_size.py](../platform/n64/tools/report_size.py) with a [QA executable](../platform/n64/testing.md) before publishing. Without it the ROM layout checks still run, but boot memory is unverified. The size check is separate from a hardware installation receipt.

Each invocation rebuilds in a disposable directory under `build/`. Only a finished ROM replaces the corresponding output. Keep ROMs, interrupted work directories and logs private. No local.toml or Git announcer library is needed. The SDK defaults to the normal installation or an explicit `N64_SDK_ROOT`.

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
