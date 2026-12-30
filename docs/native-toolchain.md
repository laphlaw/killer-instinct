# What a standalone N64 builder needs

This is a feasibility study of the [native prototype](native-builder.md) on Apple Silicon at game commit `4328d955`. The goal is a user who can supply arcade files but cannot run a VM. Keep the supported Docker path while proving a native package on a machine without developer tools.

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

Before adopting this path, test with no Xcode tools, Homebrew, system Python or network access, using an ordinary account. Validate both cartridges and audio variants. Windows also needs native executables, working shell rules or replacements, DLL discovery, and staging without privileged symlinks. Linux needs a tested runtime baseline. A successful Mac comparison settles none of those platform questions.
