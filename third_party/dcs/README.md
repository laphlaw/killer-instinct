# Native DCS decoder

Source: https://github.com/mjrgh/DCSExplorer/tree/99ce1c3474c75c1702d8b764cd5f8c446599f73d/DCSDecoder
Copyright Michael J Roberts; BSD 3-clause, see LICENSE.txt (also bundled in the app).
Only the base/native decoder and required headers are included. No ADSP CPU
emulator, ZIP loader, Windows player or external audio dependencies are used.
ROMs are user-owned generated assets and are not committed here.

Local portability changes: virtual DecoderImpl destructor for safe base-pointer
destruction; UINT32_MAX instead of a platform-width ~0UL sentinel. Files use LF.
Upstream indentation/trailing whitespace is retained to minimize vendor changes.

The N64 port also adds `AddROMReader(n, size, reader, context)` for exact,
platform-owned reads of decoder ROMs U3-U9. Decoder U2 (the owner's `u10-l1`
file) remains resident for existing boot, catalog, signature and opcode-inspection
APIs. All seven other original ROMs remain available; none is omitted or replaced.
The original `AddROM` interface and resident pointer path remain the default for
Mac callers. This is source compatibility, not a binary-layout guarantee.

Reader-backed `ROMPointer` values retain a ROM owner and logical byte offset;
their public `p` field stays null and must not be dereferenced. Existing resident
and standalone pointers keep their actual `p` addresses. Internal pointer
distances/header loops use shared helpers, and ROM presence/checksums include
reader-backed data. Invalid registrations reject without mutation. Bounds or
callback failures throw public `ROMReadError{chipSelect, offset, bytes}`; no
replacement bytes, silence or fallback are supplied. The client owns reader
context/cache lifetime and must stop or handle a failed read explicitly.

These changes do not alter decoder arithmetic, source samples, track programs or
commands. The decoder owns no new filesystem, cartridge, SD or audio-device code.
The N64 platform provides the page cache in
[`audio_rom_cache.h`](../../platform/n64/src/audio/audio_rom_cache.h).
`python3 platform/n64/tools/check_audio_reader.py` compares resident and paged
decoding against the retained 1,743,141-sample/14-command PCM oracle, including
actual eviction, cross-page reads and explicit failures. That host acceptance
does not establish physical N64 timing, DAC output or natural game chronology.
`python3 platform/n64/tools/check_audio_rom_cache.py` separately checks the actual
production cache's exact bytes, collisions, failure invalidation and bounds.

The N64 game compiles [its own copy](../../platform/n64/third_party/dcs/README.md),
which adds RSP decoding and prepared samples. Make a decoder fix in both places.

Playback entry points are in [the desktop runtime](../../platform/desktop/game/audio.cpp) and
[the N64 platform](../../platform/n64/src/audio/audio.cpp). The
[code layout](../../docs/code-layout.md#audio) summarizes the verification scope.
