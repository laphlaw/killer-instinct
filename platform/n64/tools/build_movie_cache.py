#!/usr/bin/env python3
"""Build a private, lossless N64 movie cache from the default shared C decoder.

KIVF v1: eight big-endian uint32 header words (magic, version, total bytes,
character count, frame count, width, height, character-directory offset32).
Character entries are (first frame index, frame count); frame entries are
(16-byte-aligned record offset, DCA5 record bytes, raw-frame FNV-1a).
Pixel bytes are big-endian BGR555; each independent DCA5 level1 record expands
to exactly width*height*2 bytes. Versus (default) is11 clips/514 half frames;
--kind victory is10 clips/624 full320x240 frames; --kind eyedol-victory
is a separate full-size 55-frame clip. Record lengths exclude padding.
--kind attract is16 shared scene indices/1536 clean320x240 frames.
--kind ending is38 ending/boss scene indices/3369 clean
320x240 frames, excluding evolving text. Both use the actual shared draw/resolver.
Only ending shares exact duplicate raw-frame records; existing kinds retain their
original independent records and all decoder defaults remain unchanged.
The default8KiB LZ4 matching window retains the existing output bytes.
--window-kib8|16|32|64 changes only lossless record compression; alternative
windows require explicit --output and --work paths. Target timing is separate.
No original asset or production C source is modified. Assets remain private.
"""

from __future__ import annotations

import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import struct
import subprocess
import sys
from n64_sdk import LIBDRAGON_SRC

ROOT = Path(__file__).resolve().parents[3]
MAGIC = b"KIVF"
VERSION = 1
HEADER_BYTES = 32
CHAR_DIRECTORY_OFFSET = HEADER_BYTES
CHAR_ENTRY_BYTES = 8
FRAME_ENTRY_BYTES = 12
RECORD_ALIGNMENT = 16
VERSUS_COUNTS = (47, 47, 47, 47, 47, 47, 47, 45, 47, 47, 46)
VICTORY_COUNTS = (62, 66, 62, 61, 75, 61, 52, 60, 64, 61)
LZ4_WINDOW_FLAGS = {8: 0x11, 16: 0x10, 32: 0x14, 64: 0x15}
SDK_DEFAULT = LIBDRAGON_SRC

DRIVER = r"""
#include "runtime/movie.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef KI_CACHE_VICTORY
#define KI_CACHE_VICTORY 0
#endif
#ifndef KI_CACHE_EYEDOL
#define KI_CACHE_EYEDOL 0
#endif
static unsigned le32(const unsigned char *p) {
 return p[0] | (unsigned)p[1]<<8 | (unsigned)p[2]<<16 | (unsigned)p[3]<<24;
}
int main(int argc, char **argv) {
 if (argc != 3) return 2;
 FILE *f = fopen(argv[1], "rb"); if (!f) return 3;
 if (fseek(f, 0, SEEK_END)) return 4;
 long size = ftell(f); if (size < 360 || fseek(f, 0, SEEK_SET)) return 5;
 unsigned char *data = malloc((size_t)size);
 if (!data || fread(data, 1, (size_t)size, f) != (size_t)size) return 6;
 if (fclose(f)) return 7;
 static KiMovies catalog;
 unsigned victory = KI_CACHE_VICTORY, first = KI_CACHE_EYEDOL ? 10 : 0;
 unsigned characters = KI_CACHE_EYEDOL ? 1 : victory ? 10 : 11, width = victory ? 320 : 160;
 if (!(victory ? ki_movies_victory_init(&catalog, data, (size_t)size) :
                 ki_movies_init(&catalog, data, (size_t)size))) return 8;
 f = fopen(argv[2], "wb"); if (!f) return 9;
 unsigned total = 0;
 if (KI_CACHE_EYEDOL && !ki_movies_has_victory(&catalog, first)) return 17;
 for (unsigned ch = first; ch < first + characters; ++ch) {
  const unsigned char *entry = data + 32 + ch*12;
  static uint16_t pixels[320*240]; memset(pixels, 0, sizeof(pixels));
  KiMovie movie;
  if (!ki_movie_init(&movie, data+le32(entry), le32(entry+4), data+164, data+292)) return 10;
  unsigned count = victory ? ki_movie_victory_frames(ch) : ki_movie_versus_frames(ch);
  if (movie.frames != count) return 11;
  for (unsigned frame = 0; frame < count; ++frame) {
   if (ki_movie_frame(&movie, pixels, 0, 0) != 1 || movie.width != width || movie.height != 240) return 12;
   for (unsigned y = 0; y < 240; ++y) for (unsigned x = 0; x < width; ++x) {
    unsigned value = pixels[y*320+x];
    if (fputc(value>>8, f) == EOF || fputc(value&255, f) == EOF) return 13;
   }
   ++total;
  }
  if (ki_movie_frame(&movie, pixels, 0, 0) != 0) return 14;
 }
 if (fclose(f)) return 15;
 free(data);
 printf("MOVIE_CACHE_ORACLE clips=%u frames=%u raw_frame_bytes=%u endian=big passed=1\n", characters, total, width*240*2);
 return total == (KI_CACHE_EYEDOL ? 55u : victory ? 624u : 514u) ? 0 : 16;
}
"""

ATTRACT_DRIVER = r"""
#include "runtime/attract.h"
#include <stdio.h>
#include <stdlib.h>
/* Resolve generated scenes through the shared public cycle/tick helpers.
 * No separate placement, segment or presentation-clock implementation. */
static int locate(unsigned scene, unsigned *cycle_out, unsigned *tick_out) {
 for (unsigned cycle = 0; cycle <= 5; ++cycle) {
  unsigned tick = 0;
  for (unsigned index = 0;; ++index) {
   unsigned current = ki_attract_cycle_scene(cycle, index);
   if (current == KI_ATTRACT_SCENES) break;
   unsigned local = tick;
   if (ki_attract_scene_at(cycle, &local) != current || local != 0) return 0;
   if (current == scene) { *cycle_out = cycle; *tick_out = tick; return 1; }
   tick += ki_attract_scene_ticks(current);
  }
 }
 return 0;
}
int main(int argc, char **argv) {
#ifdef KI_FRAME_EXPORT
 extern int load_scene_data(void);
 if (!load_scene_data()) return 22;
#endif
 if (argc != 3) return 2;
 FILE *f = fopen(argv[1], "rb"); if (!f) return 3;
 if (fseek(f, 0, SEEK_END)) return 4;
 long size = ftell(f); if (size <= 0 || fseek(f, 0, SEEK_SET)) return 5;
 unsigned char *data = malloc((size_t)size);
 if (!data || fread(data, 1, (size_t)size, f) != (size_t)size) return 6;
 if (fclose(f)) return 7;
 static KiAttractMedia media;
 if (!ki_attract_media_init(&media, data, (size_t)size)) return 8;
 f = fopen(argv[2], "wb"); if (!f) return 9;
 static uint16_t pixels[320*240]; unsigned total = 0;
 for (unsigned scene = 0; scene < KI_ATTRACT_SCENES; ++scene) {
  unsigned cycle, tick;
  if (!locate(scene, &cycle, &tick)) return 10;
  const KiAttractScene *info = &ki_attract_scenes[scene];
  printf("MOVIE_CACHE_SCENE index=%u source_id=%u frames=%u cycle=%u tick=%u cadence=%u hold=%u\n",
         scene, info->id, info->frames, cycle, tick, info->cadence, info->hold);
  for (unsigned frame = 0; frame < info->frames; ++frame) {
   unsigned frame_tick = ki_attract_scene_frame_tick(scene, frame);
   unsigned now = tick + frame_tick, local = now;
   if (ki_attract_scene_at(cycle, &local) != scene || local != frame_tick ||
       ki_attract_scene_frame(scene, local) != frame + 1) return 11;
   if (!ki_attract_media_draw(&media, cycle, now, pixels)) return 12;
   for (unsigned i = 0; i < 320*240; ++i)
    if (fputc(pixels[i]>>8, f) == EOF || fputc(pixels[i]&255, f) == EOF) return 13;
   ++total;
  }
 }
 if (fclose(f)) return 14;
 free(data);
 printf("MOVIE_CACHE_ORACLE clips=%u frames=%u raw_frame_bytes=153600 endian=big passed=1\n", KI_ATTRACT_SCENES, total);
 return KI_ATTRACT_SCENES == 16 && total == 1536 ? 0 : 15;
}
"""


ENDING_DRIVER = r"""
#include "runtime/ending.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void *load(const char *path, size_t *bytes) {
 FILE *f = fopen(path, "rb"); if (!f || fseek(f, 0, SEEK_END)) return NULL;
 long size = ftell(f); if (size <= 0 || fseek(f, 0, SEEK_SET)) return NULL;
 void *data = malloc((size_t)size);
 if (!data || fread(data, 1, (size_t)size, f) != (size_t)size || fclose(f)) return NULL;
 *bytes = (size_t)size; return data;
}
/* Locate the actual shared route and its scene boundary; no private lists,
 * placement or segment interpretation. Metadata remains authoritative. */
static const KiEndingSceneInfo *locate(unsigned id, unsigned *boss_out, unsigned *owner_out, unsigned *tick_out) {
 for (unsigned kind = 0; kind < 2; ++kind) {
  unsigned tick = 0, local = 0; const KiEndingSceneInfo *info;
  while ((info = ki_boss_at(kind, tick, &local))) {
   if (local) return NULL;
   if (info->id == id) { *boss_out = 1; *owner_out = kind; *tick_out = tick; return info; }
   tick += ki_ending_scene_ticks(info);
  }
 }
 for (unsigned ch = 0; ch < KI_ENDING_CHARACTERS; ++ch) {
  unsigned tick = 0, local = 0; const KiEndingSceneInfo *info;
  while ((info = ki_ending_at(ch, tick, &local))) {
   if (local) return NULL;
   if (info->id == id) { *boss_out = 0; *owner_out = ch; *tick_out = tick; return info; }
   tick += ki_ending_scene_ticks(info);
  }
 }
 return NULL;
}
int main(int argc, char **argv) {
#ifdef KI_FRAME_EXPORT
 extern int load_scene_data(void);
 if (!load_scene_data()) return 22;
#endif
 if (argc != 5) return 2;
 size_t bytes, art_bytes, ui_bytes;
 void *data = load(argv[1], &bytes), *art = load(argv[2], &art_bytes), *ui = load(argv[3], &ui_bytes);
 if (!data || !art || !ui) return 3;
 static KiEndings media; static KiSelection selection; static uint16_t pixels[320*240];
 if (!ki_endings_init(&media, data, bytes) || !ki_selection_init(&selection, art, art_bytes, ui, ui_bytes)) return 4;
 FILE *f = fopen(argv[4], "wb"); if (!f) return 5;
 unsigned total = 0, text_frames = 0;
 for (unsigned clip = 0; clip < KI_ENDING_MOVIE_CLIPS; ++clip) {
  unsigned id = ki_ending_clip(clip)->id;
  unsigned boss, owner, tick;
  const KiEndingSceneInfo *info = locate(id, &boss, &owner, &tick); if (!info) return 6;
  printf("MOVIE_CACHE_SCENE index=%u source_id=%u frames=%u boss=%u owner=%u tick=%u cadence=%u hold=%u asset=%u segments=%u x=%u y=%u\n",
         clip, id, info->frames, boss, owner, tick, info->cadence, info->hold, info->asset, info->segments, info->x, info->y);
  for (unsigned frame = 0; frame < info->frames; ++frame) {
   unsigned now = tick+frame*info->cadence, local = 0;
   const KiEndingSceneInfo *current = boss ? ki_boss_at(owner, now, &local) : ki_ending_at(owner, now, &local);
   if (current != info || local != frame*info->cadence) return 7;
   int result = boss ? ki_boss_draw(&media, &selection, owner, now, pixels) : ki_endings_draw(&media, &selection, owner, now, pixels);
   if (!result) return 8;
   text_frames += memcmp(pixels, media.player.pixels, sizeof(pixels)) != 0;
   /* The shared draw copied clean movie pixels before composing evolving text.
    * Cache only that clean canvas, retaining full original text separately. */
   for (unsigned i = 0; i < 320*240; ++i)
    if (fputc(media.player.pixels[i]>>8, f) == EOF || fputc(media.player.pixels[i]&255, f) == EOF) return 9;
   ++total;
  }
 }
 if (fclose(f)) return 10;
 free(data); free(art); free(ui);
 printf("MOVIE_CACHE_ORACLE clips=38 frames=%u raw_frame_bytes=153600 endian=big passed=1 text_frames=%u\n", total, text_frames);
 return total == 3369 && text_frames > 0 ? 0 : 11;
}
"""


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def fnv1a(data: bytes) -> int:
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def varint(value: int) -> bytes:
    result = bytearray()
    while value >= 128:
        result.append((value & 127) | 128)
        value >>= 7
    result.append(value)
    return bytes(result)


def sdk_buffer_bytes(compressed_bytes: int, raw_frame_bytes: int) -> int:
    """Mirror pinned SDK asset_buf_size, including assembly overrun/alignment."""
    size = raw_frame_bytes + (compressed_bytes >> 8) + 32 + 8
    offset = size - compressed_bytes
    size += (-offset) & 3
    return (size + 15) & ~15


class SdkLz4:
    def __init__(self, library: Path, window_kib: int = 8):
        if window_kib not in LZ4_WINDOW_FLAGS:
            raise ValueError("LZ4 window must be 8, 16, 32 or 64 KiB")
        self.distance_max = min(window_kib * 1024, 65535)
        self.lib = ctypes.CDLL(str(library))
        signatures = {
            "LZ4_compressBound": ([ctypes.c_int], ctypes.c_int),
            "LZ4_createStreamHC": ([], ctypes.c_void_p),
            "LZ4_freeStreamHC": ([ctypes.c_void_p], ctypes.c_int),
            "LZ4_setCompressionLevel": ([ctypes.c_void_p, ctypes.c_int], None),
            "LZ4_favorDecompressionSpeed": ([ctypes.c_void_p, ctypes.c_int], None),
            "LZ4_compress_HC_continue": (
                [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int],
                ctypes.c_int,
            ),
            "LZ4_decompress_safe": (
                [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int],
                ctypes.c_int,
            ),
        }
        for name, (args, result) in signatures.items():
            function = getattr(self.lib, name)
            function.argtypes, function.restype = args, result
        ctypes.c_int.in_dll(self.lib, "lz4_distance_max").value = self.distance_max

    def compress(self, raw: bytes) -> bytes:
        # The SDK limit is exported library state. Reassert it for this instance
        # so sequential callers using different windows cannot change each other.
        ctypes.c_int.in_dll(self.lib, "lz4_distance_max").value = self.distance_max
        source = ctypes.create_string_buffer(raw)
        output = ctypes.create_string_buffer(self.lib.LZ4_compressBound(len(raw)))
        state = self.lib.LZ4_createStreamHC()
        if not state:
            raise RuntimeError("LZ4_createStreamHC failed")
        try:
            self.lib.LZ4_setCompressionLevel(state, 12)
            self.lib.LZ4_favorDecompressionSpeed(state, 1)
            length = self.lib.LZ4_compress_HC_continue(state, source, output, len(raw), len(output))
        finally:
            self.lib.LZ4_freeStreamHC(state)
        if length <= 0:
            raise RuntimeError("SDK LZ4 compressor failed")
        return output.raw[:length]

    def decompress(self, compressed: bytes, raw_frame_bytes: int) -> bytes:
        source = ctypes.create_string_buffer(compressed)
        output = ctypes.create_string_buffer(raw_frame_bytes)
        length = self.lib.LZ4_decompress_safe(source, output, len(compressed), len(output))
        if length != raw_frame_bytes:
            raise RuntimeError(f"LZ4 decoded {length}, expected {raw_frame_bytes}")
        return output.raw


def dca_record(compressed: bytes, raw_frame_bytes: int, window_kib: int = 8) -> bytes:
    if window_kib not in LZ4_WINDOW_FLAGS:
        raise ValueError("LZ4 window must be 8, 16, 32 or 64 KiB")
    margin = (len(compressed) >> 8) + 32
    header = (
        b"DCA5"
        + bytes([LZ4_WINDOW_FLAGS[window_kib]])
        + varint(len(compressed))
        + varint(raw_frame_bytes)
        + varint(margin)
    )
    return header + bytes(len(header) & 1) + compressed


# Pin the approved movie bytes and timeline together, including all placements,
# frame counts, clocks and character routes. No inventory paths enter the hash.
TIMELINES = {
    "attract": "2608356cc4ea2d5515564daa5967106f67bf1a966a5f024fb8a3c4f622a67e06",
    "ending": "3dc62e16aff229005082435cb00fcaaaf7beaaaa9ecb2dde7af26509f9fab59d",
}


def frame_metadata(kind, inventory, movie_hash):
    fields = "id asset segments frames cadence hold x y".split()
    if kind == "ending":
        fields.extend(("x1", "y1", "clear"))
    if len(inventory["scenes"]) != (38 if kind == "ending" else 16):
        raise ValueError("unexpected scene count")
    words = [scene[field] for scene in inventory["scenes"] for field in fields]
    if kind == "ending":
        if len(inventory["lists"]) != 11:
            raise ValueError("unexpected ending route count")
        for row in inventory["lists"]:
            if not 1 <= len(row) <= 6:
                raise ValueError("invalid ending route")
            words.extend([len(row), *row, *([0] * (6 - len(row)))])
    data = struct.pack(f"<{len(words)}I", *words)
    if digest(bytes.fromhex(movie_hash) + data) != TIMELINES[kind]:
        raise ValueError(f"unrecognized {kind} movie or timeline")
    return data


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--kind",
        choices=("versus", "victory", "eyedol-victory", "attract", "ending"),
        default="versus",
    )
    parser.add_argument(
        "--window-kib",
        type=int,
        choices=tuple(LZ4_WINDOW_FLAGS),
        default=8,
        help="lossless LZ4 matching window (default8); alternatives need explicit output/work",
    )
    parser.add_argument("--source", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--work", type=Path)
    parser.add_argument("--selection-art", type=Path)
    parser.add_argument("--selection-ui", type=Path)
    parser.add_argument("--sdk-source", type=Path, default=SDK_DEFAULT)
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    args = parser.parse_args()
    if args.window_kib != 8 and (args.output is None or args.work is None):
        parser.error("non-default windows require explicit --output and --work paths")
    eyedol = args.kind == "eyedol-victory"
    victory = args.kind == "victory" or eyedol
    attract = args.kind == "attract"
    ending = args.kind == "ending"
    frame_counts = (
        ()
        if attract or ending
        else (55,)
        if eyedol
        else VICTORY_COUNTS
        if victory
        else VERSUS_COUNTS
    )
    characters, frames = (
        (38, 3369) if ending else (16, 1536) if attract else (len(frame_counts), sum(frame_counts))
    )
    width, height = (320 if victory or attract or ending else 160), 240
    raw_frame_bytes = width * height * 2
    frame_directory_offset = CHAR_DIRECTORY_OFFSET + characters * CHAR_ENTRY_BYTES
    data_offset = frame_directory_offset + frames * FRAME_ENTRY_BYTES
    asset_stem = (
        "ending" if ending else "attract" if attract else "victory" if victory else "selection"
    )
    default_source = ROOT / f"assets/generated/selection/{asset_stem}-movies.bin"
    bundle = ROOT / "build/macos-original-ai-glacius/KIPrototype.app/Contents/Resources/assets"
    if (attract or ending) and not default_source.exists():
        default_source = bundle / f"{asset_stem}-movies.bin"
    args.source = args.source or default_source
    frame_stem = args.kind if eyedol else asset_stem
    args.output = args.output or ROOT / f"assets/generated/selection/{frame_stem}-frames.bin"
    work_name = (
        "n64-movie-cache-builder" if args.kind == "versus" else f"n64-{args.kind}-cache-builder"
    )
    args.work = args.work or ROOT / "build" / work_name
    source, output, work, sdk = (
        path.resolve() for path in (args.source, args.output, args.work, args.sdk_source)
    )
    if output == source:
        raise ValueError("output must differ from the original source asset")
    if work == source or work == output:
        raise ValueError("work must be a directory separate from asset files")
    work.mkdir(parents=True, exist_ok=True)
    identities: dict[str, str] = {}
    source_data = source.read_bytes()
    identities[str(source)] = digest(source_data)
    text_assets = []
    if ending:
        for value, name in [
            (args.selection_art, "selection-art.bin"),
            (args.selection_ui, "selection-ui.bin"),
        ]:
            path = (value or ROOT / "assets/generated/selection" / name).resolve()
            if not path.exists() and value is None:
                path = bundle / name
            data = path.read_bytes()
            identities[str(path)] = digest(data)
            private = work / name
            private.write_bytes(data)
            text_assets.append(private)
    helpers = os.environ.get("KI_NATIVE_HELPERS")
    metadata = None
    if helpers and (attract or ending):
        report = ROOT / f"build/asset-reports/{args.kind}-movies-inventory.json"
        contents = report.read_bytes()
        identities[str(report)] = digest(contents)
        metadata = frame_metadata(args.kind, json.loads(contents), identities[str(source)])
    # Compile immutable private snapshots, retaining the actual consumed source bytes.
    oracle = work / "oracle"
    snapshot_sources = [
        "runtime/movie.c",
        "runtime/movie.h",
        "core/audio/sound.h",
        "build/generated/victory_audio_data.h",
    ]
    if attract:
        snapshot_sources += [
            "runtime/attract.c",
            "runtime/attract.h",
            "runtime/ultra64_timing.h",
            "build/generated/attract_data.h",
            "build/generated/attract_overlay_data.h",
        ]
    if ending:
        snapshot_sources += [
            "runtime/ending.c",
            "runtime/ending.h",
            "build/generated/ending_data.h",
        ]
    if helpers:
        snapshot_sources = []
    elif attract or ending:
        # Selection includes the session and its transitive game headers. Ask
        # the host compiler for the full list before isolating the decoder.
        for source_file in ("runtime/selection.c", "runtime/selection_art.c"):
            deps = subprocess.check_output(
                [args.cc, "-std=c11", "-I.", "-MM", "-MT", "snapshot", source_file],
                cwd=ROOT,
                text=True,
            )
            snapshot_sources.extend(shlex.split(deps.partition(":")[2].replace("\\\n", " ")))
    snapshot_identities = {}
    for relative in dict.fromkeys(snapshot_sources):
        path = ROOT / relative
        data = path.read_bytes()
        identities[str(path)] = digest(data)
        target = oracle / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        snapshot_identities[str(target)] = digest(data)
    private_source = work / f"{asset_stem}-movies.bin"
    private_source.write_bytes(source_data)
    driver = work / "decode.c"
    driver.write_text(ENDING_DRIVER if ending else ATTRACT_DRIVER if attract else DRIVER)
    commands: list[list[str]] = []

    def run(command: list[str | Path], log: str, data=None) -> str:
        words = [str(word) for word in command]
        commands.append(words)
        with (work / log).open("w") as stream:
            result = subprocess.run(words, input=data, stdout=stream, stderr=subprocess.STDOUT)
        details = (work / log).read_text()
        if result.returncode:
            print(details, file=sys.stderr)
            result.check_returncode()
        return details

    common = [
        args.cc,
        "-std=c11",
        "-O2",
        "-g",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-Wno-misleading-indentation",
        "-DKI_MOVIE_FAST_IDCT=0",
        f"-DKI_CACHE_VICTORY={int(victory)}",
        f"-DKI_CACHE_EYEDOL={int(eyedol)}",
        "-I" + str(oracle / "platform/desktop/macos"),
        "-I" + str(oracle),
    ]
    decoder_sources = [oracle / "runtime/movie.c"]
    if attract:
        decoder_sources.append(oracle / "runtime/attract.c")
    if ending:
        decoder_sources.append(oracle / "runtime/ending.c")
    if attract or ending:
        decoder_sources += [oracle / "runtime/selection.c", oracle / "runtime/selection_art.c"]
    if helpers:
        decoder = Path(helpers) / f"decode-{args.kind}"
        if os.name == "nt":
            decoder = decoder.with_suffix(".exe")
        manifest = Path(helpers) / "manifest.json"
        identities[str(manifest)] = digest(manifest.read_bytes())
    else:
        decoder = work / "decode"
        run([*common, driver, *decoder_sources, "-o", decoder], "decode-build.log")
    raw_path = work / f"{args.kind}-be.raw"
    oracle_log = run([decoder, private_source, *text_assets, raw_path], "decode.log", metadata)
    if (
        f"clips={characters} frames={frames} raw_frame_bytes={raw_frame_bytes} endian=big passed=1"
        not in oracle_log
    ):
        raise RuntimeError("oracle did not confirm the required exact clip/frame count")
    scenes = []
    if attract or ending:
        scenes = [
            {key: int(value) for key, value in re.findall(r"(\w+)=(\d+)", line)}
            for line in oracle_log.splitlines()
            if line.startswith("MOVIE_CACHE_SCENE ")
        ]
        if len(scenes) != characters or [scene["index"] for scene in scenes] != list(
            range(characters)
        ):
            raise RuntimeError("shared scene oracle did not enumerate each scene exactly once")
        frame_counts = tuple(scene["frames"] for scene in scenes)
        if any(count <= 0 for count in frame_counts) or sum(frame_counts) != frames:
            raise RuntimeError("shared scene frame-count contract failed")
    sdk_relative = [
        "tools/common/lz4_compress.c",
        "tools/common/lz4/lz4.c",
        "tools/common/lz4/lz4.h",
        "tools/common/lz4/lz4hc.c",
        "tools/common/lz4/lz4hc.h",
        "src/asset.c",
        "src/asset_internal.h",
        "src/compress/lz4_dec_internal.h",
        "include/asset.h",
    ]
    sdk_identities = {str(sdk / path): digest((sdk / path).read_bytes()) for path in sdk_relative}
    library = work / ("sdk-lz4.dylib" if sys.platform == "darwin" else "sdk-lz4.so")
    if helpers:
        library = Path(helpers) / library.name
    else:
        shared_flags = ["-dynamiclib"] if sys.platform == "darwin" else ["-shared", "-fPIC"]
        run(
            [args.cc, "-O2", *shared_flags, sdk / "tools/common/lz4_compress.c", "-o", library],
            "lz4-build.log",
        )
    codec = SdkLz4(library, args.window_kib)
    raw = raw_path.read_bytes()
    if len(raw) != frames * raw_frame_bytes:
        raise RuntimeError("unexpected oracle output length")
    pack = bytearray(data_offset)
    first = 0
    for character, count in enumerate(frame_counts):
        struct.pack_into(
            ">II", pack, CHAR_DIRECTORY_OFFSET + character * CHAR_ENTRY_BYTES, first, count
        )
        first += count
    if first != frames:
        raise RuntimeError("invalid static frame-count contract")
    frame_reports = []
    clip_reports = []
    unique_records = {}
    without_dedup_bytes = data_offset
    index = 0
    for character, count in enumerate(frame_counts):
        record_total = 0
        for frame in range(count):
            pixels = raw[index * raw_frame_bytes : (index + 1) * raw_frame_bytes]
            pixel_sha = digest(pixels)
            previous = unique_records.get(pixel_sha) if ending else None
            if previous is not None:
                original_index, offset, record_bytes, compressed_bytes = previous
                if (
                    raw[original_index * raw_frame_bytes : (original_index + 1) * raw_frame_bytes]
                    != pixels
                ):
                    raise RuntimeError("raw frame digest collision; refusing deduplication")
                compressed = bytes(
                    pack[offset + record_bytes - compressed_bytes : offset + record_bytes]
                )
            else:
                compressed = codec.compress(pixels)
                record = dca_record(compressed, raw_frame_bytes, args.window_kib)
                pack.extend(bytes((-len(pack)) & (RECORD_ALIGNMENT - 1)))
                offset, record_bytes = len(pack), len(record)
                pack.extend(record)
                if ending:
                    unique_records[pixel_sha] = (index, offset, record_bytes, len(compressed))
            if codec.decompress(compressed, raw_frame_bytes) != pixels:
                raise RuntimeError(f"lossless roundtrip failed: character{character} frame{frame}")
            checksum = fnv1a(pixels)
            struct.pack_into(
                ">III",
                pack,
                frame_directory_offset + index * FRAME_ENTRY_BYTES,
                offset,
                record_bytes,
                checksum,
            )
            without_dedup_bytes += ((-without_dedup_bytes) & (RECORD_ALIGNMENT - 1)) + record_bytes
            frame_reports.append(
                {
                    "character": character,
                    "frame": frame,
                    "offset": offset,
                    "record_bytes": record_bytes,
                    "compressed_bytes": len(compressed),
                    "raw_fnv1a": checksum,
                    "raw_sha256": pixel_sha,
                    "sdk_scratch_bytes": sdk_buffer_bytes(len(compressed), raw_frame_bytes),
                }
            )
            record_total += record_bytes
            index += 1
        clip_reports.append({"character": character, "frames": count, "record_bytes": record_total})
    if len(pack) > 0xFFFFFFFF:
        raise RuntimeError("cache exceeds uint32 container limits")
    struct.pack_into(
        ">4s7I",
        pack,
        0,
        MAGIC,
        VERSION,
        len(pack),
        characters,
        frames,
        width,
        height,
        CHAR_DIRECTORY_OFFSET,
    )
    # Verify final serialized index/ranges after header patching, not just working lists.
    for index, frame in enumerate(frame_reports):
        offset, length, checksum = struct.unpack_from(
            ">III", pack, frame_directory_offset + index * FRAME_ENTRY_BYTES
        )
        if (
            offset != frame["offset"]
            or offset % RECORD_ALIGNMENT
            or length != frame["record_bytes"]
        ):
            raise RuntimeError("serialized frame-directory mismatch")
        if offset < data_offset or length > len(pack) - offset or checksum != frame["raw_fnv1a"]:
            raise RuntimeError("serialized frame-directory bounds/checksum mismatch")
    if any(
        digest(Path(path).read_bytes()) != identity for path, identity in sdk_identities.items()
    ):
        raise RuntimeError("SDK source changed during this build; rerun from stable inputs")
    if any(digest(Path(path).read_bytes()) != identity for path, identity in identities.items()):
        raise RuntimeError("source or input changed during this build; output was not replaced")
    receipt = {
        "passed": True,
        "kind": args.kind,
        "scope": f"{frames} default-decoder {args.kind} images; exact host lossless roundtrip, no target/runtime acceptance",
        "format": {
            "magic": MAGIC.decode(),
            "version": VERSION,
            "byte_order": "big",
            "header_bytes": HEADER_BYTES,
            "characters": characters,
            "frames": frames,
            "width": width,
            "height": height,
            "raw_frame_bytes": raw_frame_bytes,
            "character_directory_offset": CHAR_DIRECTORY_OFFSET,
            "character_entry_bytes": CHAR_ENTRY_BYTES,
            "frame_directory_offset": frame_directory_offset,
            "frame_entry_bytes": FRAME_ENTRY_BYTES,
            "data_offset": data_offset,
            "record_alignment": RECORD_ALIGNMENT,
            "pixels": "big-endian BGR555; clean shared ending decoder canvas, no text"
            if ending
            else "big-endian BGR555; clean shared attract full frame"
            if attract
            else "big-endian BGR555; original full frame"
            if victory
            else "big-endian BGR555; unmirrored original left half",
            "raw_fnv1a": f"32-bit FNV-1a over all{raw_frame_bytes} big-endian pixel bytes",
        },
        "compression": {
            "sdk_level": 1,
            "algorithm": "LZ4HC",
            "compression_level": 12,
            "window_kib": args.window_kib,
            "distance_max": codec.distance_max,
            "favor_decompression_speed": True,
            "records": f"independent DCA5, flags0x{LZ4_WINDOW_FLAGS[args.window_kib]:02x}, lengths exclude alignment padding",
        },
        "source_identities": identities,
        "sdk_identities": sdk_identities,
        "source_snapshot_identities": snapshot_identities,
        "builder_sha256": digest(Path(__file__).read_bytes()),
        "driver_sha256": digest(driver.read_bytes()),
        "decoder_binary_sha256": digest(decoder.read_bytes()),
        "compressor_binary_sha256": digest(library.read_bytes()),
        "oracle_raw_bytes": len(raw),
        "oracle_raw_sha256": digest(raw),
        "output": str(output),
        "output_bytes": len(pack),
        "output_sha256": digest(pack),
        "roundtrip_frames": frames,
        "frame_reports": frame_reports,
        "clips": clip_reports,
        "max_record_bytes": max(frame["record_bytes"] for frame in frame_reports),
        "max_sdk_scratch_bytes": max(frame["sdk_scratch_bytes"] for frame in frame_reports),
        "commands": commands,
    }
    if attract or ending:
        receipt["scenes"] = scenes
        receipt["format"]["catalog"] = (
            "original ending/boss scene ID minus32"
            if ending
            else "ki_attract_scenes[] indices, not fighter IDs"
        )
    if ending:
        receipt["deduplication"] = {
            "enabled": True,
            "unique_records": len(unique_records),
            "reused_frame_entries": frames - len(unique_records),
            "without_dedup_bytes": without_dedup_bytes,
            "saved_bytes": without_dedup_bytes - len(pack),
            "rule": "raw SHA-256 plus exact full-frame byte equality; immutable record reuse",
        }
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_name(output.name + ".tmp")
    temporary.write_bytes(pack)
    if digest(temporary.read_bytes()) != receipt["output_sha256"]:
        raise RuntimeError("written cache verification failed")
    temporary.replace(output)
    (work / "acceptance.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(
        json.dumps(
            {
                key: receipt[key]
                for key in (
                    "passed",
                    "output",
                    "output_bytes",
                    "output_sha256",
                    "roundtrip_frames",
                    "max_record_bytes",
                    "max_sdk_scratch_bytes",
                )
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
