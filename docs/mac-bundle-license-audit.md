# Apple Silicon KI builder redistribution audit

**Decision — hold public distribution of this archive.** This is a technical
review for a free direct download such as GitHub Releases. It is not legal
clearance. Confirm applicable copyright, trademark, patent and contract law
with counsel for the intended countries. An internal repository exception
does not grant third-party rights.

## What was examined

- Local `KI-Mac.tar.gz`, 119,053,428 bytes, SHA-256
  `695550ccba5cfbac0371f940c580f60bb9a66dd107cc71209e0e3ad923b43762`.
  The package's `revision` is `5d348c0357503c7bfec682a9d7d60fd6e9c045c7`.
  The [assembly script](../tools/ki-builder/mac_bundle.py) was subsequently
  recorded at `2f55ddb`. Record both the game and packaging revisions.
- 6,520 regular files, including 313 native Mach-O files. Inspected load
  commands, SDK archives, package metadata, embedded notices, local recipes,
  and the linked SummerCart64 ELF. Matched 28 files to Homebrew kegs via
  arm64 UUIDs. A UUID is provenance evidence, not proof of matching source
  after relocation and local signing.
- The kit copies a whole Git export, parts of two SDK trees, libraries,
  tools and Python wheels. The [existing notices](../THIRD_PARTY_NOTICES.md)
  describe the checkout. Their statements about tools being installed
  separately are inaccurate for this bundle. No complete corresponding
  source set or bundle-wide license directory was found.
- This review does not establish the provenance of every statically linked
  object, generated header, SDK extension or private voice agreement. Recheck
  every platform and release. No public distribution or hardware test was done.

## Release blockers

### 1. Game material and branding

The archive requires the user's arcade files, but it **already includes**
the following items under `source/`. Review the source release separately
since some of the same files are already tracked.

| Evidence | Action |
| --- | --- |
| Three screenshots in `docs/images/`, including the character select and two fights | Remove documentation images from the package. Use an explicit source allowlist. |
| `platform/n64/assets/opening/` contains generated KI, Nintendo, Rare and Ultra 64 logo geometry. `platform/n64/tools/logo3d/` includes traced letter outlines and measurement scripts. | Review the shapes, names, presentation and artwork. Obtain permission, replace with original material or generate locally where legally appropriate. Removing the screenshots alone leaves the logos. |
| Rooftop meshes, `audio_spectral_clash_deck.h`, `boxing_gym_native_audio_pages.h`, and `assets/shadow_trail_profile.h` under the N64 tree | Document which values are functional measurements versus copied expression. Move uncertain material to local generation or obtain clearance. The numerical shadow profile merits a narrower review than the artwork. |
| `content/audio/announcer/super-combo.mp3` and `content/audio/ultra64/year-2025.mp3` | Omit unused material. Keep proof of authorship, performance and voice permissions. Verify the generation date, applicable ElevenLabs plan, model terms, attribution and right to redistribute the standalone clip. If unresolved, accept a user-supplied clip or ship original-year mode only after retesting. |

Keep original ROMs, disks, KI 2013 recordings, converted assets, finished
ROMs, private ELFs and test captures outside all release archives. Verify the
source archive for compliance separately. Get a rights review of the port,
asset extraction and public branding. Distinguish compatibility from official
endorsement. [Xbox's fan rules](https://www.xbox.com/en-US/developers/rules)
restrict reverse engineering for covered uses and flag third-party audio.
They do not establish permission for this arcade port. See also
[ElevenLabs terms](https://elevenlabs.io/terms-of-use) and the US distinction
between [methods and expression](https://www.law.cornell.edu/uscode/text/17/102)
and [exclusive rights](https://www.law.cornell.edu/uscode/text/17/106).

### 2. ARM OpenMAX DL in libdragon

The primary SDK reports libdragon `39d0d609`. A second, different
`libdragon.a` and header tree under `n64/toolchain/mips64-elf/` report
`5cb976aa`. The upstream Unlicense does not clear every nested work.

- The bundle contains 49 files under
  `n64/src/libdragon/src/video/h264_decoder/omxdl/`. ARM implementation files
  identify OpenMAX DL 1.0.2 revision 9641 with 2007–08 copyright notices.
  No matching redistribution grant was established. Khronos headers have
  separate specification implementation terms.
- Both static archives contain ARM/OpenMAX symbols. The tested ELF retains
  `omxVCM4P10_PredictIntraChroma_8x8` and `armVCM4P10_ZigZag`, verified with
  `mips64-elf-nm --defined-only`. Many other sections are discarded.
  **Deleting the source directory would still ship the code in the archives.**
- [Google's OpenMAX note](https://android.googlesource.com/platform/external/chromium_org/third_party/openmax_dl/%2B/e54a7bd24d0484f56f1dec8660a401e5af964cda/README.chromium)
  describes a BSD relicense for a particular import. Do not extend that
  permission to this video implementation without matching the files and grant.
- Obtain a verifiable grant or replace the affected implementation. Remove
  the redundant SDK after verifying the include and linker search paths.
  Rebuild the SDK and check sources, both archives, link map, inline code
  and final ELF. Test decoding, frame output, performance and memory again.
  A changed SDK hash also affects the fast triangle path in
  [game.mk](../platform/n64/mk/profiles/game.mk).

### 3. Apple-supplied runtime

`helpers/export-fall` loads `lib/libclang_rt.asan_osx_dynamic.dylib`,
copied from Xcode and modified during relocation. Apple's installed
acknowledgments mention LLVM on page 208. I could not tie that general
notice to this particular compiler-rt build and all its modifications.
Check [Xcode agreement sections 2.5, 2.7 and 8.1](https://images.apple.com/legal/sla/docs/xcode.pdf)
and the exact installed license. Do not infer a blanket ban or a grant from
the Xcode path. Prefer building a compatible runtime from a pinned
[upstream compiler-rt](https://github.com/llvm/llvm-project/blob/main/compiler-rt/LICENSE.TXT)
with the applicable LLVM notices and exceptions, or remove this dependency
from the release exporter while retaining sanitizer testing in development.
Retest stage 8 and 9 caches and their lossless round trips.

### 4. Source obligations for shipped tools

A free download still distributes copies. The current design invokes independent
command-line tools through files and subprocesses. The aggregate provision in
[GPLv3 §5](https://spdx.org/licenses/GPL-3.0-only.html) supports keeping
independent KI code under MIT. Review each linked program separately. Do not
apply one project-wide EULA or treat a linked library as an independent tool.

| Shipped items | Required release work or unresolved check |
| --- | --- |
| FFmpeg 8.0.1 (keg 8.0.1_2) and seven FFmpeg libraries | `ffmpeg -L` reports GPLv3 or later. Configuration enables GPL and version 3, x264 and x265. Ship GPLv3 text, notices and matching source for the configured build, linked dependencies as applicable, patches, configuration and build/install scripts. [FFmpeg 8.0.1 licensing](https://github.com/FFmpeg/FFmpeg/blob/n8.0.1/LICENSE.md). |
| x264 r3222, x265 4.1, LAME 3.100 | Keg recipes indicate GPL-2.0-or-later for x264 and x265, LGPL-2.0-or-later for LAME. Preserve options and document compatible license choices. Include matching source. Drop x265 and LAME if unused by rebuilding FFmpeg. x264 is used by the current movie workflow. Recheck every catalog hash after changes. |
| GNU Make 4.4.1, GCC 14.2.0, Binutils 2.44, compiler internals, wrappers and plugins | Include GPLv3 and applicable file-level licenses, notices and matching sources, headers, configuration, target patches and installation recipes. The [toolchain pins](../tools/ci/n64-toolchain.sha256) are useful leads, not a source delivery. GCC's actual Mac configuration uses Homebrew libraries. Retain versions and patches for this build. Verify the license of each bundled support file. |
| GMP 6.3.0, MPFR 4.2.2, MPC 1.4.1, isl 0.28 | GMP offers GPL/LGPL alternatives. MPFR and MPC are LGPLv3+ per recipes. isl is MIT. Ship library notices, applicable texts and corresponding library sources. Preserve replacement or relinking rights where relying on the LGPL. |
| chdman 0.289 | The [main source](https://github.com/mamedev/mame/blob/mame0289/src/tools/chdman.cpp) is BSD-3-Clause. The [link recipe](https://github.com/mamedev/mame/blob/mame0289/scripts/src/tools.lua#L53-L77) also pulls in utilities, 7z and OS code. [MAME's tagged COPYING](https://github.com/mamedev/mame/blob/mame0289/COPYING) specifies GPLv2 for the whole, while [Homebrew](https://formulae.brew.sh/formula/rom-tools) reports GPL-2.0-or-later. Establish the exact linked file set and compatible terms. Conservatively provide GPLv2 text, exact MAME source, recipes and third-party notices. Do not assume an upgrade right. Alternative — omit chdman and require validated raw input, with CHD support clearly disabled. |

For downloads, use adjacent, no-extra-charge source archives on the same
release page. Follow [GPLv2 §3](https://spdx.org/licenses/GPL-2.0-only.html)
and [GPLv3 §§4–6](https://spdx.org/licenses/GPL-3.0-only.html). Include the
preferred form for modification, relevant interfaces, local edits, build
and installation scripts, dependency versions, relocation and signing steps.
Identify changes and dates where required. Keep source available alongside each
binary release. Links to changing upstream repositories, bottle URLs and hashes
alone do not satisfy this plan. Review any third-party material in source packs
before publishing them. No need to include private signing keys in this plan.

For [LGPLv3 §4](https://spdx.org/licenses/LGPL-3.0-only.html) and
[LGPLv2.1 §6](https://spdx.org/licenses/LGPL-2.1-only.html), check the version
selected, notices, source for distributed libraries, reverse engineering for
debugging modifications, and a working replacement or relinking route. Test a
modified library on a signed Mac build. Review signature enforcement and
applicable installation-information rules. Do not assume dynamic linking alone
suffices. Keep GPLv2-only and GPLv3 components separate where necessary.

## Other components to account for

| Group | Evidence and action |
| --- | --- |
| Project and bundled source | Preserve MIT, DCSExplorer BSD-3-Clause including both forks and host helpers, Zstd BSD option, Tiny3D MIT with patch history, nlohmann/json MIT, PicoSHA2 MIT, stb_truetype MIT option, Barlow OFL 1.1, Ares patch ISC and all applicable copyright, condition and disclaimer text. Remove unused desktop, QA and hardware content from the release export when possible. |
| N64 runtime and host SDK tools | Include libdragon Unlicense plus separate FatFs, Opus/CELT, pl_mpeg MIT, Android H.264 Apache-2.0, LZ4 BSD-2-Clause, Shrinkler custom terms, apultra zlib-style and divsufsort MIT notices. Verify USB and libcart ancestry, boot code, fonts, SDK build inputs and static tool dependencies. Review the Shrinkler exceptions. Keep change notices, license and applicable NOTICE entries under [Apache §4](https://www.apache.org/licenses/LICENSE-2.0). |
| Target libraries | Newlib 4.4.0 has [multiple file-specific licenses](https://sourceware.org/newlib/COPYING.NEWLIB). Collect the matching newlib and libgloss notices, including startup and board libraries. Preserve GCC runtime notices and [exception 3.1](https://spdx.org/licenses/GCC-exception-3.1.html) where granted. Verify eligible compilation for libgcc and libstdc++. The exception for eligible target code does not excuse compiler redistribution. |
| Python | CPython 3.14.4 includes `lib/python3.14/LICENSE.txt`. Preserve it, bundled notices and a change summary for relocation and pruning under the [PSF terms](https://docs.python.org/3.14/license.html). Add matching OpenSSL 3.0.19 Apache-2.0 license and applicable notices, ncurses/panel 6.5 notices, Python's Zstd copy, and check any compiled-in third-party code. |
| Wheels | NumPy 2.4.4 and SciPy 1.17.1 carry BSD and bundled terms. Pillow 12.2.0 carries its own license and dependency notices. Preserve the full dist-info licenses and embedded notices. Reconcile Pillow's 18 dylibs and static components, including FreeType, JPEG, AVIF, X11, HarfBuzz, TIFF, PNG, WebP, Brotli, OpenJPEG, LCMS, liblzma and zlib-ng. Select and satisfy FreeType's applicable attribution terms. |
| Other host libraries | Retain licenses and notices for SDL3 3.4.18 (zlib), FLAC 1.5.0 library and Ogg 1.3.6 (BSD), utf8proc 2.12.0 (MIT plus Unicode data), dav1d 1.5.3, SVT-AV1 4.0.1, libvpx 1.15.2, Opus 1.6.1, LZ4 1.10.0 and Zstd 1.5.7 (BSD options as applicable). Verify individual upstream PATENTS files, grants, attribution and exceptions. Remove unused codecs by rebuilding. |
| Platform | The launcher references macOS system libraries, shell and utilities. The archive contains links to base utilities. Keep those OS programs external. The QA emulator is separate. Local ad hoc signing is not public release signing or notarization. |

The N64 ROM is a separate rights question. Compiling with GCC does not
automatically place the game under GPL. Code and assets actually copied into
the ROM still matter. Do not distribute the finished ROM based on this review.
Check codec patents independently of software licenses in each intended
market, especially AVC encoding and decoding and any retained HEVC support.
The [FFmpeg legal page](https://ffmpeg.org/legal.html) does not provide
patent clearance. Free distribution alone is not a patent determination.

## Release checklist

1. Obtain written clearance or remove the game and third-party items flagged
   above. Record the evidence, scope and responsible reviewer per item.
2. Stage only required files from clean, pinned builds. Drop the second SDK,
   five object files, five dependency files and `assetcomp.a` accidentally copied
   under `tools/common` after testing what the recipes need. Replace broad
   source copies with allowlists. Rebuild with neutral prefixes. **56 regular
   files contained the local home path**, including linker scripts and binaries.
   The SDK assertion fix in the ROM did not sanitize the kit.
3. Add a readable bundle-specific `THIRD_PARTY_NOTICES`, `LICENSES/` and
   `SOURCES.md` at the archive root. Map every component to version, source,
   license choice, changes and notices. Preserve original texts. Include a
   machine-readable inventory with hashes and build recipes.
4. Prepare matching, reviewed source archives for each covered distribution.
   Test a rebuild from those sources plus ordinary build prerequisites.
   Keep GPL notices visible and avoid additional restrictions. Review patents,
   branding, voice rights and download terms with qualified counsel.
5. Reaudit the final extracted archive and any source downloads. Test for
   private content, local paths, missing notices and blocked library replacement.
   Recheck both cartridges, playback, ROM space and boot heap after changes.
   Sign and notarize the actual candidate subject to the license choices.

**Suggested order** — first resolve the game assets and ARM implementation,
then remove the Apple runtime uncertainty. Only then invest in packaging the
full toolchain sources. Separate downloads can simplify maintenance but do not
eliminate obligations on anything the project distributes.
