# Third-party notices

The [MIT License](LICENSE) covers only the project's own code. The components
below keep their own licenses. Each vendored copy has its license file beside it.

## Vendored in this repository

| Component | Version | License | Where | Used by |
| --- | --- | --- | --- | --- |
| DCS decoder (DCSExplorer) | Upstream `99ce1c34`, with local changes | BSD 3-Clause, Copyright 2023 Michael J Roberts | [`third_party/dcs`](third_party/dcs/LICENSE.txt) | Desktop game, N64 component programs |
| DCS decoder, N64 copy | Same upstream, with N64 changes | BSD 3-Clause, same license | [`platform/n64/third_party/dcs`](platform/n64/third_party/dcs/LICENSE.txt) | N64 game |
| Zstandard decoder (`zstddeclib.c`) | 1.5.7 | BSD 3-Clause or GPLv2, at the user's choice. This project uses it under BSD 3-Clause. Copyright Meta Platforms, Inc. and affiliates | [`platform/n64/third_party/zstd`](platform/n64/third_party/zstd/LICENSE) | N64 game |
| nlohmann/json (`json.hpp`) | 3.11.3 | MIT, Copyright 2013-2022 Niels Lohmann | [`third_party/nlohmann`](third_party/nlohmann/LICENSE.MIT) | Linux desktop build |
| PicoSHA2 (`picosha2.h`) | Master snapshot, pinned by hash in its README | MIT, Copyright 2017 okdshin | [`third_party/picosha2`](third_party/picosha2/LICENSE) | Linux desktop build |
| Tiny3D changes (`chicago_rooftop.patch`) | Applies to Tiny3D `222c3f13` | MIT, Copyright 2023 Max Bebök | [`platform/n64/third_party/tiny3d`](platform/n64/third_party/tiny3d/LICENSE) | N64 game |
| Ares changes (QA emulator patches) | Apply to Ares `f605d520` | ISC, Copyright 2004-2025 ares team, Near et al | [`platform/n64/tools/ares`](platform/n64/tools/ares/LICENSE) | Automated N64 tests, not shipped |
| libdragon LZ4 decoder, adapted | From libdragon `39d0d609` | Unlicense (public domain), as part of libdragon. Author Giovanni Bajo | [`platform/n64/src/frontend/media/media_lz4.S`](platform/n64/src/frontend/media/media_lz4.S) | N64 game |

The DCS decoder's own README in each folder lists the local changes.

The spoken year "2025" in
[`content/audio/ultra64/year-2025.mp3`](content/audio/ultra64/year-2025.mp3)
is an ElevenLabs generation supplied by the project owner. Its SHA-256 is in
[`provenance.json`](content/audio/ultra64/provenance.json). The narration it is
spliced into is arcade audio and is not in the repository.

The Super Combo call in
[`content/audio/announcer/super-combo.mp3`](content/audio/announcer/super-combo.mp3)
was made for this port by the project owner. Its SHA-256 is in the voice pack's
[`sources.json`](content/packs/voices/ki-enhanced/sources.json).

## Fetched or installed separately

These are not in the repository. The build finds them on your machine. The N64
game links libdragon and Tiny3D into the ROM. The Windows package ships
`SDL2.dll` and copies SDL2's license beside it as `SDL2-LICENSE.txt`.

| Component | Version used | License | Used by |
| --- | --- | --- | --- |
| [libdragon](https://github.com/DragonMinded/libdragon) | `39d0d6096130836a65710da6730290701d060272` | Unlicense (public domain) | N64 game and component programs |
| [Tiny3D](https://github.com/HailToDodongo/tiny3d) | `222c3f13ed1bf99e91b83604385d9d4b864946d9` | MIT, Copyright 2023 Max Bebök | N64 game |
| [SDL2](https://www.libsdl.org/) | 2.32.10 for Windows; the system package on Linux | zlib, Copyright 1997-2025 Sam Lantinga | Linux and Windows desktop builds |

libdragon's source tree includes parts from other projects with their own
licenses. These were found linked into the N64 game. Where libdragon's copy
carries no notice, the upstream repository was checked.

| Part | License |
| --- | --- |
| FatFs (`src/fatfs`), used for the SD card | FatFs license (BSD-style, one condition), Copyright ChaN |
| pl_mpeg (`src/video/pl_mpeg`), with the [RSP chroma fix](platform/n64/third_party/libdragon/mpeg1-chroma.patch) for MPEG-1 movies | MIT, Copyright 2019 Dominic Szablewski |
| Opus and CELT decoder (`src/audio/opus`) | BSD 3-Clause, per the file headers. Copyright Xiph.Org Foundation, CSIRO, Jean-Marc Valin, Gregory Maxwell and others |
| H.264 decoder (`src/video/h264_decoder`), from Android, used for the opening movie | Apache 2.0, Copyright 2009 The Android Open Source Project |
| OpenMAX DL files in that decoder (`src/video/h264_decoder/omxdl`) | **Not determined.** The files say "(c) Copyright 2007-2008 ARM Limited. All Rights Reserved." or carry Khronos Group terms, and give no license grant. They came to libdragon with Android's decoder |
| `src/usb.c`, from N64-UNFLoader, compiled by `platform/n64/src/io/cart_usb.c` | No notice in the file. The upstream N64-UNFLoader repository is licensed under the WTFPL, version 2 |
| libcart (`src/libcart`), adapted by libdragon | No notice in the files. The upstream libcart repository is licensed under MIT-0, Copyright 2022-2023 devwizard |

Host tools that pack N64 assets compile LZ4 from libdragon's
`tools/common/lz4` (BSD 2-Clause, Copyright Yann Collet). That code is not in
the ROM.

## Tools used during development

These are run, not shipped: GNU Make, GCC or Clang, Python, NumPy, FFmpeg,
liblz4, libzstd, the N64 GCC toolchain, clang-format, ruff and the Ares
emulator. Each has its own license.

## Game data

Killer Instinct game data, including graphics, audio, movies and the arcade
program, belongs to its rights holders. It is not covered by this project's
license, and you must supply it from your own copy of the arcade game.

The build makes the tables in `core/generated/` from your ROM files; they are
not tracked. A few tracked N64 files still hold data derived from the arcade
game: the rooftop meshes in `platform/n64/src/arenas`,
`platform/n64/src/audio/audio_spectral_clash_deck.h` and
`platform/n64/src/audio/boxing_gym_native_audio_pages.h`. The project plans to
generate these locally too.
