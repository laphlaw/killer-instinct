#!/usr/bin/env python3
"""Package verified cartridge FMV streams and losslessly repack playable assets."""

import argparse
import ctypes
import hashlib
import json
import re
import shutil
from pathlib import Path
import struct
import subprocess
import tempfile

from compression_libs import compression_library
from playable_assets import MANIFEST, accepted
from playable_audio import GYM_PAGE_BYTES, bank_header, read_gym_pages
from pack_sky_fall import pack_sky_fall, pack_desert_fall
from pack_stage_views import pack_stage_views
from cartridge_cinematics import cartridge_cinematics_table, repack_bank
from fighter_pages import (
    body_row_spans,
    finisher_pages,
    max_whole_cinematic_glow_bytes,
    pack_fighter_tails,
    page_priorities,
)

SELECTION_ASSETS = ("selection-ui.bin", "selection-art.bin")
SELECTION_PAGE = 16384


def expand_dfs(data, output):
    assert data[12:24] == b"DragonFS 2.1"
    (table,) = struct.unpack_from(">I", data, 8)
    count, names = struct.unpack_from(">II", data, table)
    for _, name_location, offset, length in struct.iter_unpack(
        ">4I", data[table + 8 : table + 8 + 16 * count]
    ):
        start = names + (name_location & 0xFFFFF)
        name = data[start : start + (name_location >> 20) - 1].decode()
        path = output / name
        assert path.is_relative_to(output) and ".." not in Path(name).parts
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data[offset : offset + length])


class Zstd:
    def __init__(self, path):
        self.lib = ctypes.CDLL(path)
        for name in ("ZSTD_compressBound", "ZSTD_compress", "ZSTD_decompress"):
            getattr(self.lib, name).restype = ctypes.c_size_t
        self.lib.ZSTD_compressBound.argtypes = [ctypes.c_size_t]
        self.lib.ZSTD_compress.argtypes = [
            ctypes.c_void_p,
            ctypes.c_size_t,
            ctypes.c_char_p,
            ctypes.c_size_t,
            ctypes.c_int,
        ]
        self.lib.ZSTD_decompress.argtypes = [
            ctypes.c_void_p,
            ctypes.c_size_t,
            ctypes.c_char_p,
            ctypes.c_size_t,
        ]
        self.lib.ZSTD_isError.argtypes = [ctypes.c_size_t]

    def record(self, page, levels):
        buffer = ctypes.create_string_buffer(self.lib.ZSTD_compressBound(len(page)))
        record = page
        for level in levels:
            size = self.lib.ZSTD_compress(buffer, len(buffer), page, len(page), level)
            assert not self.lib.ZSTD_isError(size)
            if size < len(record):
                record = buffer.raw[:size]
        if len(record) < len(page):
            decoded = ctypes.create_string_buffer(len(page))
            assert self.lib.ZSTD_decompress(decoded, len(page), record, len(record)) == len(page)
            assert decoded.raw == page
        return record


# Rare, Nintendo, Ultra 64 and Killer Instinct: real-time logos in the opening.
REALTIME_CLIPS = {"attract-01", "attract-03", "attract-04", "attract-05"}


def pack_gym_pages(filesystem, lz4, header):
    """Keep the native music decoder's page boundaries and logical byte offsets."""
    source = Path(__file__).resolve().parents[2] / "src/audio/boxing_gym_native_audio_pages.h"
    pages = read_gym_pages(source.read_text())
    asset = filesystem / "gym-native-audio.bin"
    raw = asset.read_bytes()
    data = bytearray()
    directory = []
    if sum(count for _, count in pages) != len(raw):
        raise ValueError("Music page directory does not cover gym-native-audio.bin")
    for start, count in pages:
        # block() verifies the decoded bytes against the original before returning.
        block = lz4.block(raw[start : start + count], GYM_PAGE_BYTES - 8)
        assert block and start // 16 < 65536
        directory.append(f"    {{{start // 16}, {len(block)}, {len(data)}}},")
        data.extend(block)
        data.extend(bytes(-len(data) % 16))
    header.write_text(
        f"#define GYM_PACKED_BYTES {len(data)}\n"
        "static const GymBlock gym_blocks[] = {\n" + "\n".join(directory) + "\n};\n"
    )
    asset.write_bytes(data)
    return len(raw) - len(data)


def pack_fighters(source, filesystem, zstd, lz4, cinematics_header, flat_stages, saved):
    from arena_storage import store_camera_maps

    groups = json.loads((source / "groups.json").read_text())
    cinematic_banks = {}
    raw_banks = []
    for name, magic, table in (
        ("fighter-stream.bin", b"KIFB", "groups"),
        ("fighter-effects.bin", b"KIFE", "character_effects"),
    ):
        raw = (source / name).read_bytes()
        packed = filesystem / name
        base = packed.read_bytes()
        assert struct.unpack_from(">4s3I", raw) == (magic, 3, 11, len(raw)), name
        assert (
            len(raw) >= len(base) and raw[:12] == base[:12] and raw[16 : len(base)] == base[16:]
        ), name
        # The ordinary tables reference this complete raw prefix. Cinematics
        # may also reuse bytes in the prefix, so preserve their logical offsets.
        split = max(g["offset"] + g["bytes"] for fighter in groups[table] for g in fighter)
        split = (split + 15) & ~15
        assert 16 < split <= len(base) < len(raw)
        raw, moved = repack_bank(raw, groups, name, split)
        cinematic_banks[name] = len(raw), moved
        raw_banks.append((raw, split))
    header = cartridge_cinematics_table(cinematic_banks)
    glow_capacity = max_whole_cinematic_glow_bytes(raw_banks[1][0], header)
    header += f"#define KI_N64_CINEMATIC_GLOW_FULL_READ_BYTES {glow_capacity}\n"
    weights = page_priorities(raw_banks, header)
    for name, (raw, split), cold in zip(
        cinematic_banks,
        raw_banks,
        pack_fighter_tails(
            raw_banks,
            weights,
            zstd.record,
            lz4.block,
            row_spans=body_row_spans(raw_banks[0], header),
            # Reserve space for all timeout poses. Split the remaining LZ4
            # allowance between weighted reads and known finisher bursts.
            fast_page_budget=48 * 1024,
            bonus_pages=finisher_pages(raw_banks, header),
            bonus_bytes=min(saved, 48 * 1024),
        ),
        strict=True,
    ):
        packed = filesystem / name
        prefix = bytearray(raw[:split])
        if name == "fighter-stream.bin":
            store_camera_maps(flat_stages, prefix, groups)
        packed.write_bytes(struct.pack(">4s3I", b"KFI1", split, len(cold), 0) + prefix + cold)
        print(f"{name}: {split} direct bytes, {len(cold)} compressed inline bytes")
    cinematics_header.write_text(header)


def compact_selection_ui(ui, art):
    """Keep the original widget, actor, font and backdrop data at rebased addresses."""
    bank = struct.unpack_from("<I", ui, 20)[0]
    base = 0x885A0000
    addresses = struct.unpack_from("<59I", ui, bank)
    portraits = addresses[0] - base
    widgets = addresses[0x38 // 4] - base
    extras = addresses[0xC8 // 4] - base
    backdrops = addresses[0xD4 // 4] - base
    # The native painter reads all fourteen pictures from KISA. The arcade
    # images between the last font and first backdrop have no native readers.
    assert ui[:4] == b"KISU" and art[:4] == b"KISA" and bank == 18720
    assert 256 <= portraits < widgets < extras < backdrops < len(ui) - bank
    assert ui[bank + portraits : bank + widgets] == art[struct.unpack_from("<I", art, 16)[0] :]
    assert addresses[-1] == base + len(ui) - bank
    out = bytearray(ui[: bank + portraits])
    out.extend(ui[bank + widgets : bank + extras])
    out.extend(ui[bank + backdrops :])
    for slot, address in enumerate(addresses):
        if 0x38 <= slot * 4 < 0xC8:
            assert widgets <= address - base < extras
            address -= widgets - portraits
        elif slot * 4 >= 0xD4:
            assert backdrops <= address - base <= len(ui) - bank
            address -= len(ui) - len(out)
        else:
            address = 0
        struct.pack_into("<I", out, bank + slot * 4, address)
    struct.pack_into("<I", out, 8, len(out))
    struct.pack_into("<I", out, 24, len(out) - bank)
    return bytes(out)


class SelectionLz4:
    def __init__(self, path):
        self.lib = ctypes.CDLL(path)
        self.lib.LZ4_createStreamHC.restype = ctypes.c_void_p
        self.lib.LZ4_freeStreamHC.argtypes = (ctypes.c_void_p,)
        self.lib.LZ4_resetStreamHC_fast.argtypes = (ctypes.c_void_p, ctypes.c_int)
        self.lib.LZ4_compress_HC_continue.argtypes = (
            ctypes.c_void_p,
            ctypes.c_void_p,
            ctypes.c_void_p,
            ctypes.c_int,
            ctypes.c_int,
        )
        self.lib.LZ4_decompress_safe_usingDict.argtypes = (
            ctypes.c_void_p,
            ctypes.c_void_p,
            ctypes.c_int,
            ctypes.c_int,
            ctypes.c_void_p,
            ctypes.c_int,
        )
        self.lib.LZ4_compress_HC.argtypes = (
            ctypes.c_void_p,
            ctypes.c_void_p,
            ctypes.c_int,
            ctypes.c_int,
            ctypes.c_int,
        )
        self.lib.LZ4_decompress_safe.argtypes = (
            ctypes.c_void_p,
            ctypes.c_void_p,
            ctypes.c_int,
            ctypes.c_int,
        )

    def block(self, page, capacity):
        work = ctypes.create_string_buffer(capacity)
        length = self.lib.LZ4_compress_HC(page, work, len(page), capacity, 12)
        if not 0 < length < len(page):
            return b""
        decoded = ctypes.create_string_buffer(len(page))
        assert self.lib.LZ4_decompress_safe(work, decoded, length, len(page)) == len(page)
        assert decoded.raw == page
        return work.raw[:length]

    def pack(self, raw):
        assert raw[:4] in (b"KISU", b"KISA")
        source = ctypes.create_string_buffer(raw)
        decoded = ctypes.create_string_buffer(len(raw))
        source_address = ctypes.addressof(source)
        decoded_address = ctypes.addressof(decoded)
        work = ctypes.create_string_buffer(self.lib.LZ4_compressBound(SELECTION_PAGE))
        directory, packed = bytearray(), bytearray()
        stream = self.lib.LZ4_createStreamHC()
        assert stream
        try:
            self.lib.LZ4_resetStreamHC_fast(stream, 12)
            for at in range(0, len(raw), SELECTION_PAGE):
                page = raw[at : at + SELECTION_PAGE]
                length = self.lib.LZ4_compress_HC_continue(
                    stream, source_address + at, work, len(page), len(work)
                )
                assert length > 0
                if length < len(page):
                    previous = min(at, 65536)
                    size = self.lib.LZ4_decompress_safe_usingDict(
                        work,
                        decoded_address + at,
                        length,
                        len(page),
                        decoded_address + at - previous,
                        previous,
                    )
                    assert size == len(page)
                    record = work.raw[:length]
                else:
                    ctypes.memmove(decoded_address + at, source_address + at, len(page))
                    record = page
                directory.extend(struct.pack(">II", len(packed), len(record)))
                packed.extend(record)
                packed.extend(bytes(-len(packed) % 16))
            assert decoded.raw == raw
        finally:
            self.lib.LZ4_freeStreamHC(stream)

        directory += bytes(-len(directory) % 16)
        return (
            struct.pack(">4s3I", b"KIU1", len(raw), 16 + len(directory), SELECTION_PAGE)
            + directory
            + packed
        )


def libdragon_slice_hint(video):
    # libdragon's H.264 reader uses the videoconv64 LDSZ SEI to read ahead
    # across the 64 KiB input buffer. Insert it without changing any picture.
    boundaries = list(re.finditer(rb"\x00\x00(?:\x00)?\x01", video))
    assert boundaries and boundaries[0].start() == 0
    starts = [match.start() for match in boundaries] + [len(video)]
    largest = max(b - a for a, b in zip(starts, starts[1:]))
    assert largest + 4 < 65536
    first_picture = next(match.start() for match in boundaries if video[match.end()] & 31 in (1, 5))
    payload = b"LIBDRAGON" + bytes(7) + b"LDSZ\x01" + struct.pack(">I", largest)
    rbsp = bytes([5, len(payload)]) + payload + b"\x80"
    escaped = bytearray()
    zeroes = 0
    for value in rbsp:
        if zeroes == 2 and value <= 3:
            escaped.append(3)
            zeroes = 0
        escaped.append(value)
        zeroes = zeroes + 1 if value == 0 else 0
    return video[:first_picture] + b"\x00\x00\x00\x01\x06" + escaped + video[first_picture:]


def encode_ima(source, gain_db):
    # Store mono IMA WAV blocks without the RIFF container. The game's DAC
    # plays them at 15625 Hz, and each block can be read with one PI DMA.
    payload = subprocess.check_output(
        [
            "ffmpeg",
            "-nostdin",
            "-v",
            "error",
            "-i",
            source,
            "-map",
            "0:a:0",
            "-af",
            f"volume={gain_db}dB",
            "-ac",
            "1",
            "-ar",
            "15625",
            "-c:a",
            "adpcm_ima_wav",
            "-block_size",
            "256",
            "-trellis",
            "8",
            "-f",
            "data",
            "-",
        ]
    )
    return payload


def pack_combo_voice(source, output, gain_db):
    payload = encode_ima(source, gain_db)
    if not 0 < len(payload) <= 32 * 1024 or len(payload) % 256:
        raise ValueError(f"{source} must fit in 32 KiB of 256-byte ADPCM blocks")
    output.write_bytes(payload)


def pack_music(source, output, seconds, *, gain_db):
    import wave

    with wave.open(str(source), "rb") as audio:
        frames = audio.getnframes()
        if (audio.getnchannels(), audio.getsampwidth(), audio.getframerate()) != (1, 2, 31250):
            raise ValueError(f"{source} must be mono 31250 Hz 16-bit PCM")
        if not 31250 <= frames <= seconds * 31250:
            raise ValueError(f"{source} must be between 1 and {seconds} seconds")
    samples = (frames + 1) // 2
    payload = encode_ima(source, gain_db)
    if len(payload) != ((samples + 504) // 505) * 256:
        raise ValueError(f"Invalid music block count for {source}")
    # End loops on the final sample, excluding IMA block padding.
    output.write_bytes(struct.pack(">I12x", samples) + payload)
    return output.stat().st_size


# Optional predecoded music windows, grouped by DCS command. The title
# shares 9 with character select. Retain the original ROMs for every cue.
MUSIC_CACHES = {
    9: "361ae2 769370",
    1: "12119a 324256 534356 7246ea 7278f8",
    36: "10541e 107a8e 108fdc 20a2ba 20e6e8 3053a8 30696a 308018 405700 407db8 504b64 506020 7076ac",
    44: "15d4fc 15dbe4 15e3ea 162f04 25a33a 46c880 46cffe 5665f4 63df74 6409e2 642d00 76095e 761e98",
}


def fit_music(filesystem, source, header, music_bytes, select):
    """Drop only redundant PCM caches. Unlisted streams use the native DCS decoder."""
    original = source.read_text()
    frames = dict(re.findall(r"\{0x([0-9a-f]{6}),(\d+)\}", original))
    if not frames or bank_header(frames) != original:
        raise ValueError("Unexpected audio bank layout")
    saved = 0
    # Leave room for the player, DFS records and alignment.
    target = music_bytes + 8192
    for command in (9, 1, 36, 44) if select else (1, 36, 44):
        keys = MUSIC_CACHES[command].split()
        for key in sorted(keys, key=lambda k: int(frames[k]), reverse=True):
            path = filesystem / "logpcm" / f"{key}.pcm"
            saved += path.stat().st_size
            path.unlink()
            del frames[key]
            if saved >= target:
                header.write_text(bank_header(frames))
                print(f"Alternate music: {music_bytes} bytes, released {saved} bytes of PCM cache")
                return
    raise ValueError("Alternate music exceeds the available audio cache space")


def package(args):
    from arena_storage import prepare_stage_caches
    from title_storm import pack_title_storm

    base = args.assets.read_bytes()
    assert hashlib.sha256(base).hexdigest() in accepted(
        json.loads(MANIFEST.read_text())["assets.dfs"]
    )
    zstd = Zstd(compression_library("zstd", args.zstd))
    lz4 = SelectionLz4(compression_library("lz4", args.lz4))
    catalog = json.loads(args.catalog.read_text())
    approved = catalog["budget_modes"]["6.25"]
    metadata = (args.streams / "ending-metadata.bin").read_bytes()
    expected = catalog["ending_metadata"]
    assert (
        len(metadata) == expected["bytes"]
        and hashlib.sha256(metadata).hexdigest() == expected["sha256"]
    ), (
        f"{args.streams}/ending-metadata.bin does not match the catalog. Replace it with "
        "assets/generated/selection/ending-metadata.bin from platform/n64/tools/prepare_ending_metadata.py."
    )
    replacements = {}
    if args.versus_mpeg1:
        replacements.update(
            (clip, (args.versus_mpeg1 / f"{clip}.m1v", info))
            for clip, info in catalog["versus_mpeg1"].items()
        )
    if args.attract_mpeg1:
        replacements.update(
            (clip, (args.attract_mpeg1 / f"{clip}.m1v", info))
            for clip, info in catalog["attract_mpeg1"].items()
        )
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        filesystem = root / "romfs"
        expand_dfs(base, filesystem)
        with tempfile.TemporaryDirectory(dir=root) as work:
            pack_sky_fall(filesystem / "stage9/fall-cache.bin", args.mkasset, work)
        pack_desert_fall(filesystem)
        decoded_title = root / "cabinet-title.bin"
        subprocess.run(
            [args.mkasset, "-c", "0", "-o", root, filesystem / decoded_title.name], check=True
        )
        pack_title_storm(filesystem, decoded_title.read_bytes())
        (filesystem / "ending-metadata.bin").write_bytes(metadata)
        flat_stages = prepare_stage_caches(filesystem, args.mkasset, zstd)
        saved = pack_gym_pages(
            filesystem, lz4, args.cartridge_cinematics.with_name("gym_audio_blocks.h")
        )
        print(f"Native music page savings: {saved} bytes")
        music_bytes = 0
        if args.alt_select:
            # Match the original DCS track at the N64 mixer output.
            music_bytes += pack_music(
                args.alt_select, filesystem / "alt-select.adpcm", 32, gain_db=-13.7
            )
        if args.alt_credits:
            music_bytes += pack_music(
                args.alt_credits, filesystem / "alt-credits.adpcm", 83, gain_db=-9
            )
        if music_bytes:
            fit_music(
                filesystem,
                args.assets.with_name("audio-vadpcm-bank.h"),
                args.cartridge_cinematics.with_name("music-bank.h"),
                music_bytes,
                args.alt_select,
            )
        pack_fighters(
            args.fighter_banks,
            filesystem,
            zstd,
            lz4,
            args.cartridge_cinematics,
            flat_stages,
            saved,
        )
        for arena in ("catwalk", "factory", "temple"):
            bank = filesystem / f"zz-{arena}-packed-strips.bin"
            bank.write_bytes(pack_stage_views(bank.read_bytes()))
        ui, art = (filesystem / name for name in SELECTION_ASSETS)
        pictures = art.read_bytes()
        ui.write_bytes(lz4.pack(compact_selection_ui(ui.read_bytes(), pictures)))
        art.write_bytes(lz4.pack(pictures))
        # The decoder loads U10 in full at boot.
        asset = filesystem / "audio/u10-l1"
        with tempfile.TemporaryDirectory(dir=tmp) as work:
            subprocess.run([args.mkasset, "-c", "1", "-w", "64", "-o", work, asset], check=True)
            copy = Path(work) / asset.name
            raw = asset.read_bytes()
            asset.write_bytes(copy.read_bytes())
            subprocess.run([args.mkasset, "-c", "0", "-o", work, asset], check=True)
            assert copy.read_bytes() == raw
        if args.finisher_replays:
            (filesystem / "finisher-replays.bin").write_bytes(args.finisher_replays.read_bytes())
        if args.ultra_combo:
            pack_combo_voice(args.ultra_combo, filesystem / "ultra-combo.adpcm", -8.25)
        if args.combo_breaker:
            pack_combo_voice(args.combo_breaker, filesystem / "combo-breaker.adpcm", -9.25)
        fmvs = filesystem / "fmv"
        fmvs.mkdir()
        names = {}
        entries = {}
        video_bytes = 0
        replacement_delta = 0
        mpeg1_bytes = 0
        for clip in catalog["clips"]:
            name = clip["id"]
            if "mpeg1" in clip:
                expected = clip["mpeg1"]
                video = (args.streams / f"{name}.m1v").read_bytes()
                rate = clip["ticks_per_frame"] // 2
                frames = clip["frames"]
                assert (
                    len(video) == expected["bytes"]
                    and hashlib.sha256(video).hexdigest() == expected["sha256"]
                ), name
                assert video.count(b"\0\0\1\0") == frames * rate, name
                (fmvs / f"{name}.m1v").write_bytes(video)
                entries[name] = (name, (1 << 31) | rate << 24 | frames)
                mpeg1_bytes += len(video) + 20
                continue
            info = clip["encodes"][str(approved["clips"][name])]
            data = (args.streams / (name + ".h264")).read_bytes()
            digest = hashlib.sha256(data).hexdigest()
            assert digest == info["sha256"] and len(data) == info["bytes"], name
            source = names.setdefault(digest, name)
            if name == source:
                if name in REALTIME_CLIPS and args.opening:
                    pass  # drawn by a real-time logo: no stream on the cart
                elif name in replacements:
                    path, expected = replacements[name]
                    mpeg = path.read_bytes()
                    assert len(mpeg) == expected["bytes"]
                    assert hashlib.sha256(mpeg).hexdigest() == expected["sha256"]
                    if name == "attract-06":
                        # The N64 MPEG decoder reads up to 64 bits ahead for a VLC.
                        # Give TJ Combo's final slice room to finish at end of file.
                        mpeg += bytes(8)
                    (fmvs / (source + ".m1v")).write_bytes(mpeg)
                    if name.startswith("selection-") or (
                        args.attract_mpeg1 and name.startswith("attract-")
                    ):
                        # Account for the approved faster encodes. The linker
                        # also enforces the complete ROM size limit.
                        replacement_delta += len(mpeg) - len(libdragon_slice_hint(data))
                else:
                    (fmvs / (source + ".h264")).write_bytes(libdragon_slice_hint(data))
                video_bytes += len(data)
            entries[name] = (source, clip["frames"])
        assert len(entries) == 75 and len(names) == 70
        assert video_bytes == approved["video_bytes"]
        index = bytearray()
        for prefix, count in (("selection", 11), ("victory", 10), ("attract", 16), ("ending", 38)):
            for i in range(count):
                name, frames = entries[f"{prefix}-{i:02d}"]
                if name in replacements:
                    frames |= 1 << 31
                index.extend(struct.pack(">16sI", name.encode(), frames))
        # Keep the existing family offsets and append the new victory clip.
        eyedol = catalog["eyedol_victory"]
        name = eyedol["id"]
        assert name not in entries
        video = args.eyedol_victory.read_bytes()
        expected = eyedol["mpeg1"]
        assert (
            len(video) == expected["bytes"]
            and hashlib.sha256(video).hexdigest() == expected["sha256"]
        )
        assert video.count(b"\0\0\1\0") == eyedol["frames"], name
        (fmvs / (name + ".m1v")).write_bytes(video)
        frames = eyedol["frames"] | (1 << 31)
        index.extend(struct.pack(">16sI", name.encode(), frames))
        entries[name] = (name, frames)
        (fmvs / "index.bin").write_bytes(index)
        eyedol_bytes = len(video) + 20
        if args.opening:
            shutil.copytree(args.opening / "opening", filesystem / "opening", dirs_exist_ok=True)
        subprocess.run([args.mkdfs, args.output, filesystem], check=True)
        movie_bytes = sum(p.stat().st_size for p in fmvs.iterdir())
        assert movie_bytes <= (
            approved["budget_mib"] * 1024 * 1024 + replacement_delta + mpeg1_bytes + eyedol_bytes
        )
        print(
            f"{args.output}: {args.output.stat().st_size} bytes, {len(entries)} clips, "
            f"{movie_bytes} video and index bytes"
        )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("assets", "output", "mkdfs", "catalog", "streams", "mkasset", "fighter-banks"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument(
        "--cartridge-cinematics",
        type=Path,
        metavar="HEADER",
        required=True,
        help="Path for the generated inline fighter cinematics table",
    )
    parser.add_argument("--alt-select", type=Path)
    parser.add_argument("--alt-credits", type=Path)
    parser.add_argument("--finisher-replays", type=Path)
    parser.add_argument("--ultra-combo", type=Path, help="Enhanced Ultra Combo recording")
    parser.add_argument("--combo-breaker", type=Path, help="Enhanced Combo Breaker recording")
    parser.add_argument("--eyedol-victory", type=Path, required=True)
    parser.add_argument("--attract-mpeg1", type=Path)
    parser.add_argument("--opening", type=Path, help="root containing the opening logo modules")
    parser.add_argument("--versus-mpeg1", type=Path)
    parser.add_argument("--zstd", metavar="PATH", help="override the zstd library path")
    parser.add_argument("--lz4", metavar="PATH", help="override the lz4 library path")
    args = parser.parse_args()
    package(args)


if __name__ == "__main__":
    main()
