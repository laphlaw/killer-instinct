#!/usr/bin/env python3
"""Check the parts of the N64 asset bundle builder that need no arcade data.

build_playable_assets.py checks the real bundle against playable_assets.json;
these tests use small stand-ins.
"""

import importlib.util
import json
from pathlib import Path
import re
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

N64 = Path(__file__).resolve().parents[2]
ROOT = N64.parents[1]
sys.path.insert(0, str(N64 / "tools/packaging"))
import build_playable_assets as bundle  # noqa: E402
import cart64_fmv  # noqa: E402
import compression_libs  # noqa: E402
import cartridge_cinematics  # noqa: E402
import fighter_pages  # noqa: E402
import pack_sky_fall  # noqa: E402
import playable_assets  # noqa: E402
import playable_audio as audio  # noqa: E402


def ending_metadata(clips):
    """An ending file prefix: header, filler, 16-byte clip entries, tail."""
    first = 64
    sizes = {clip: 0x100 * (clip - 0x21) for clip in clips}
    tail = b"tail" * 4
    end = first + 16 * len(clips) + len(tail)
    offset = end
    entries = bytearray()
    for clip in clips:
        entries += struct.pack("<4I", clip, offset, sizes[clip], clip & 7)
        offset += sizes[clip]
    header = struct.pack("<4s7I", b"KIED", 2, offset, 32, 5, 48, first, end)
    return header + b"c" * (first - len(header)) + entries + tail


def gym_trace(frames):
    """dcs_streams frames output: every frame has 1 + frame % 3 coefficients."""
    trace = bytearray()
    for key, count in zip(audio.GYM_STREAMS, frames):
        trace += struct.pack(">IH", int(key, 16), count) + bytes(range(16))
        for frame in range(count):
            words = 1 + frame % 3
            record = bytearray(audio.GYM_RECORD_BYTES)
            struct.pack_into(">I", record, 0, frame)
            struct.pack_into(">H", record, 80, words)
            trace += record + b"".join(struct.pack(">I", n << 16 | 1) for n in range(words))
    return bytes(trace)


class CompressionLibraryTest(unittest.TestCase):
    @patch("sys.platform", "darwin")
    @patch("compression_libs.subprocess.check_output")
    def test_active_homebrew(self, brew):
        for root in ("/usr/local", "/opt/homebrew", "/custom brew"):
            for name in ("lz4", "zstd"):
                with self.subTest(root=root, name=name):
                    prefix = f"{root}/opt/{name}"
                    brew.return_value = prefix + "\n"
                    with patch.object(Path, "is_file", return_value=True):
                        actual = compression_libs.compression_library(name)
                    self.assertEqual(actual, f"{prefix}/lib/lib{name}.dylib")
                    brew.assert_called_with(["brew", "--prefix", name], text=True)

    @patch("compression_libs.subprocess.check_output")
    def test_override_and_linux_skip_brew(self, brew):
        with patch("sys.platform", "darwin"):
            self.assertEqual(compression_libs.compression_library("lz4", "custom"), "custom")
        with patch("sys.platform", "linux"):
            for name in ("lz4", "zstd"):
                self.assertEqual(compression_libs.compression_library(name), f"lib{name}.so.1")
        brew.assert_not_called()


class CartridgeUiTest(unittest.TestCase):
    def test_rebase_preserves_palette_flags_and_flash_offsets(self):
        base = 0x885A0000
        bank = 18720
        pictures = bytes(range(64))
        art = b"KISA" + bytes(12) + struct.pack("<I", 20) + pictures
        ui = bytearray(bank + 256)
        ui.extend(pictures + b"W" * 128 + b"X" * 32 + b"B" * 80)
        struct.pack_into("<4s6I", ui, 0, b"KISU", 1, len(ui), 32, 17184, bank, len(ui) - bank)
        offsets = (
            [256] * 14 + [320] * 6 + [324] + [336] * 29 + [448] * 3 + list(range(480, 561, 16))
        )
        struct.pack_into("<59I", ui, bank, *(base + offset for offset in offsets))
        packed = cart64_fmv.compact_selection_ui(ui, art)
        self.assertEqual(packed[bank + 256 :], b"W" * 128 + b"B" * 80)
        self.assertEqual(struct.unpack_from("<I", packed, 8)[0], len(packed))
        self.assertEqual(struct.unpack_from("<I", packed, 24)[0], len(packed) - bank)
        self.assertEqual(struct.unpack_from("<I", packed, bank + 0x50)[0], base + 260)
        first, end = struct.unpack_from("<I12xI", packed, bank + 0xD8)
        self.assertEqual(end, base + len(packed) - bank)
        self.assertEqual(end - first, 64)
        with self.assertRaises(AssertionError):
            cart64_fmv.compact_selection_ui(ui, art[:-1])

    def test_cached_fall_keeps_all_six_movie_trees(self):
        header = b"\x03\x01\x00\x04\x01" + b"".join(
            struct.pack("<H", n) + bytes(n) for n in range(1, 7)
        )
        self.assertEqual(pack_sky_fall.movie_header(header + b"pixels"), header)
        with self.assertRaises(AssertionError):
            pack_sky_fall.movie_header(header[:-1])


class EndingDirectoryTest(unittest.TestCase):
    def test_the_eyedol_clips_are_left_out_and_the_rest_packed(self):
        full = ending_metadata(range(0x22, 0x44))
        result = bundle.ending_directory(full)
        self.assertEqual(len(result), len(full) - 48)
        magic, _, total, *_, first, end = struct.unpack_from("<4s7I", result)
        self.assertEqual((magic, first, end), (b"KIED", 64, len(result)))
        self.assertEqual(result[:16], full[:8] + result[8:12] + full[12:16])
        self.assertEqual(result[32:first], full[32:first])
        entries = [struct.unpack_from("<4I", result, first + 16 * i) for i in range(31)]
        self.assertNotIn(0x2A, [clip for clip, *_ in entries])
        offset = end
        for clip, start, size, frames in entries:
            self.assertEqual((start, size, frames), (offset, 0x100 * (clip - 0x21), clip & 7))
            offset += size
        self.assertEqual(total, offset)
        self.assertEqual(result[-16:], full[-16:])

    def test_a_directory_without_the_eyedol_clips_is_rejected(self):
        with self.assertRaises(AssertionError):
            bundle.ending_directory(ending_metadata(range(0x22, 0x2A)))


class FighterBankTest(unittest.TestCase):
    def test_compact_groups_preserve_aliases_and_every_field(self):
        raw = dict(offset=12, bytes=128, frames=2, actual_group=3)
        fields = ("offset", "bytes", "frames", "actual_group", "body_rle", "additive_rle")
        groups = [[dict(raw, offset=c * 200 + i) for i in range(200)] for c in range(11)]
        groups[1] = [raw.copy() for _ in range(200)]
        for i, field in enumerate(fields):
            groups[1][i][field] = raw.get(field, 0) + 1
        rows, bases, indices = cartridge_cinematics.compact_groups(groups)
        self.assertEqual(len(rows), 2000 + 7)
        for character, entries in enumerate(groups):
            for group, entry in enumerate(entries):
                index = indices[character][group]
                self.assertLess(index, 200)
                self.assertEqual(
                    rows[bases[character] + index], tuple(entry.get(key, 0) for key in fields)
                )
        groups[0].pop()
        with self.assertRaisesRegex(ValueError, "200 ordinary groups"):
            cartridge_cinematics.compact_groups(groups)

    def test_the_prefix_keeps_the_header_but_its_length(self):
        size = bundle.FIGHTER_BANK_PREFIX["fighter-effects.bin"]
        bank = bytearray(range(256)) * (size // 256 + 2)
        bank[:16] = struct.pack(">4s3I", b"KIFE", 3, 11, len(bank))
        prefix = bundle.fighter_bank_prefix(bytes(bank), "fighter-effects.bin")
        self.assertEqual(len(prefix), size)
        self.assertEqual(struct.unpack_from(">4s3I", prefix), (b"KIFE", 3, 11, size))
        self.assertEqual(prefix[16:], bank[16:size])

    def test_no_mercy_body_and_glow_keep_every_native_pose_even_for_shared_groups(self):
        poses = [
            struct.pack("<4h", 0, 0, 2, 1) + bytes([6, 0, 0, 2, color, color + 2])
            for color in (2, 6, 10, 14)
        ]
        offsets = [24 + i * len(poses[0]) for i in range(4)]
        size = offsets[-1] + len(poses[-1])
        group = struct.pack("<2xBxI4I", 4, size, *offsets) + b"".join(poses)
        # TJ's stream 3 participates in No Mercies in both banks. Give another
        # stream the same group so a later alias cannot overwrite that decision.
        entry = dict(offset=16, bytes=size, frames=4)
        other = dict(offset=16 + size, bytes=size, frames=4)
        filler = dict(offset=16 + size * 2, bytes=size, frames=4)
        fighters = [[dict(**filler, glow=filler) for _ in range(25)] for _ in range(11)]
        fighters[0][3] = fighters[0][21] = dict(**entry, glow=entry)
        fighters[0][22] = dict(**other, glow=other)
        raw = bytes(16) + group * 3
        for name in cartridge_cinematics.BANKS:
            with self.subTest(bank=name):
                packed, locations = cartridge_cinematics.repack_bank(
                    raw, {"cinematics": fighters}, name, 16
                )
                offset, length = locations[0, 3]
                self.assertEqual(locations[0, 21], (offset, length))
                self.assertEqual(packed[offset : offset + length], group)
                # The separate cinematic group still follows the cartridge budget policy.
                self.assertLess(locations[0, 22][1], size)

    def test_timeout_and_humiliation_preserve_independent_groups_for_every_fighter(self):
        poses = [
            struct.pack("<4h", 0, 0, 2, 1) + bytes([6, 0, 0, 2, n, n + 2]) for n in (2, 6, 10, 14)
        ]
        group = struct.pack("<2xBxI4I", 4, 80, 24, 38, 52, 66) + b"".join(poses)

        def entry(index):
            desc = dict(offset=16 + index * len(group), bytes=len(group), frames=4)
            return dict(**desc, glow=desc)

        fighters = [[entry(0) for _ in range(25)] for _ in range(11)]
        for i, fighter in enumerate(fighters):
            for j, stream in enumerate((9, 16, 17)):
                fighter[stream] = entry(3 * i + j + 1)
        # Orchid's No Mercy stream shares the native timeout group.
        fighters[4][20] = fighters[4][9]
        paired = bytearray(group)
        for pos in (24, 38, 52, 66):
            paired[pos + 13] = group[pos + 12]
        for name in cartridge_cinematics.BANKS:
            packed, locations = cartridge_cinematics.repack_bank(
                bytes(16) + group * 34, {"cinematics": fighters}, name, 16
            )
            for fighter in range(11):
                for stream in (9, 16, 17):
                    offset, length = locations[fighter, stream]
                    reduce = stream == 9 and name == "fighter-stream.bin"
                    self.assertEqual(packed[offset : offset + length], paired if reduce else group)
            offset, length = locations[4, 20]
            self.assertEqual(packed[offset : offset + length], group)

    def test_timeout_pairs_restart_at_each_run_and_keep_held_frames(self):
        rows = bytes([12, 0, 0, 3, 1, 2, 3, 0, 2, 2, 4, 5, 1, 6, 0, 0, 2, 6, 7])
        expected = bytes([12, 0, 0, 3, 1, 1, 3, 0, 2, 2, 4, 4, 1, 6, 0, 0, 2, 6, 6])
        size = 20 + 8 + len(rows)
        header = struct.pack("<2xBxI3I4h", 3, size, 20, size, 20, -2, 3, 7, 3)
        self.assertEqual(cartridge_cinematics.timeout_body(header + rows, 3), header + expected)

    def test_body_row_fields_match_decoder_fixture(self):
        page = bytes([99, 10, 6, 3, 2, 10, 12, 16, 1, 1, 14, 1, 88, 5, 32, 1, 1, 16, 77])
        frames = []

        def compress(data, levels):
            frames.append(data)
            return b"x"

        self.assertEqual(fighter_pages.pack_body_rows(page, [(1, 12), (13, 18)], compress), b"xx")
        header = struct.pack(">7H", 2, 3, 3, 1, 12, 13, 18)
        fields = bytes([2, 0, 1, 6, 16, 32, 3, 1, 254, 2, 1, 255])
        self.assertEqual(frames, [header + fields, bytes([99, 10, 12, 14, 88, 16, 77])])

    def test_finisher_reads_follow_poses_across_page_boundaries(self):
        page = fighter_pages.PAGE_BYTES
        prefix = 32
        # Two poses, then a held frame that reuses pose 2.
        group = struct.pack("<2xBxI3I", 3, 44, 20, 28, 44) + bytes(24)

        def pages(start, **reads):
            spans = fighter_pages.finisher_reads(bytes(start) + group, (start, 44, 3), **reads)
            return [p for span in spans for p in fighter_pages.covered_pages(prefix, *span)]

        start = prefix + page - 36
        self.assertEqual(pages(start), [0, 1])
        self.assertEqual(pages(start, header=True), [0])
        self.assertEqual(pages(start, poses=(2,)), [0, 1])
        self.assertEqual(pages(start, tails=(2,)), [1])
        self.assertEqual(pages(start, tails=(3,)), [1])
        # An end exactly on the boundary belongs to the preceding page.
        self.assertEqual(pages(start - 8, tails=(2,)), [0])
        self.assertEqual(pages(start + page, header=True, tails=(2,)), [1, 2])
        self.assertEqual(pages(prefix - 8, header=True), [0])

    def test_finisher_reads_reject_stale_pose_numbers_and_missing_groups(self):
        raw = struct.pack("<2xBxII", 1, 20, 12) + bytes(8)
        for request in (dict(poses=(0,)), dict(tails=(-1,)), dict(poses=(2,))):
            with self.subTest(request=request), self.assertRaisesRegex(ValueError, "1..1"):
                list(fighter_pages.finisher_reads(raw, (0, len(raw), 1), **request))
        for group in ((0, 0, 0), (1, len(raw), 1)):
            with self.subTest(group=group), self.assertRaisesRegex(ValueError, "cinematic group"):
                list(fighter_pages.finisher_reads(raw, group))

    def test_cinematic_lz4_is_ranked_and_funded_by_other_pages(self):
        page = fighter_pages.PAGE_BYTES
        banks = [(b"A" * page + b"B" * page, 0), (b"C" * page, 0)]
        weights = {(0, 0): 3, (0, 1): 1, (1, 0): 1}

        def zstd(raw, levels):
            return raw[: 8000 if levels == (12,) or raw.startswith(b"A") else 5000]

        def lz4(raw, capacity):
            self.assertEqual(capacity, page - fighter_pages.LZ4_GUARD)
            return raw[: 9800 if raw.startswith(b"A") else 6500]

        body, effects = fighter_pages.pack_fighter_tails(banks, weights, zstd, lz4)
        self.assertEqual(body[:4], b"KFZ2")
        self.assertEqual(effects[:4], b"KFZ1")
        offset, extent = struct.unpack_from(">2I", body, 16)
        self.assertEqual((offset, extent), (0, 9800 | fighter_pages.LZ4_FLAG))
        self.assertEqual(struct.unpack_from(">I", body, 28)[0], 5000)
        self.assertEqual(struct.unpack_from(">I", effects, 20)[0], 5000)
        self.assertLessEqual(len(body) + len(effects) + fighter_pages.ARCHIVE_RESERVE, 24056)

        # The extra allocation pays for one more padded block. A repeated
        # request for the original fast page must not consume it.
        body, effects = fighter_pages.pack_fighter_tails(
            banks,
            weights,
            zstd,
            lz4,
            bonus_pages=[(0, 0), (1, 0), (1, 0), (0, 1)],
            bonus_bytes=1504,
        )
        self.assertEqual(struct.unpack_from(">I", body, 20)[0], 9800 | fighter_pages.LZ4_FLAG)
        self.assertEqual(struct.unpack_from(">I", body, 28)[0], 5000)
        self.assertEqual(struct.unpack_from(">I", effects, 20)[0], 6500 | fighter_pages.LZ4_FLAG)

    def test_ordinary_pages_keep_cinematic_priorities_and_literal_fallback(self):
        page = fighter_pages.PAGE_BYTES
        prefix = 16 + 2 * page
        raw = bytes(16) + b"A" * page + b"B" * page + b"C" * 64
        banks = [(raw, prefix), (raw, prefix)]

        def zstd(data, levels):
            self.assertEqual(data, b"C" * 64)
            return b"zz"

        def lz4(data, capacity):
            self.assertEqual(capacity, page - fighter_pages.LZ4_GUARD)
            return b"" if data.startswith(b"B") else data[:3]

        body, effects = fighter_pages.pack_fighter_tails(
            banks, {}, zstd, lz4, bonus_pages=[(1, 0)], direct_prefixes=[prefix, 16]
        )
        self.assertEqual(struct.unpack_from(">4s3I", body), (b"KFZ1", 64, page, 1))
        self.assertEqual(body[24:26], b"zz")
        self.assertEqual(struct.unpack_from(">4s3I", effects), (b"KFZ2", len(raw) - 16, page, 3))
        fast = fighter_pages.LZ4_FLAG | 3
        self.assertEqual(
            struct.unpack_from(">6I", effects, 16), (0, fast, 16, page, 16 + page, fast)
        )
        self.assertEqual(effects[40:43], b"AAA")
        self.assertEqual(effects[56 : 56 + page], b"B" * page)
        self.assertEqual(effects[56 + page : 59 + page], b"CCC")
        for split in (-1, 15, prefix + page):
            with self.subTest(split=split), self.assertRaisesRegex(ValueError, "whole pages"):
                list(
                    fighter_pages.pack_fighter_tails(
                        banks, {}, zstd, lz4, direct_prefixes=[prefix, split]
                    )
                )


class GymPagesTest(unittest.TestCase):
    def test_music_directory_accepts_whitespace_and_ignores_unrelated_pairs(self):
        header = "int other[][2] = {\n    {0,64},\n};\n"
        header += "".join(
            f"boxing_gym_pages_{key} [ ] = {{\n\t{{ {i * 32},\n 32 }} }};\n"
            for i, key in enumerate(audio.GYM_STREAMS)
        )
        self.assertEqual(audio.read_gym_pages(header), [(i * 32, 32) for i in range(7)])

    def test_music_directory_rejects_missing_or_invalid_entries(self):
        header = "".join(
            f"boxing_gym_pages_{key}[] = {{{{{i * 32},32}},}};\n"
            for i, key in enumerate(audio.GYM_STREAMS)
        )
        for replacement in ("", "{0,bad},", "{16,32},", "{0,0},", "{0,33},", "{0,8208},"):
            with self.subTest(replacement=replacement), self.assertRaises(ValueError):
                audio.read_gym_pages(header.replace("{0,32},", replacement, 1))

    def test_music_blocks_preserve_logical_page_locations(self):
        source = (N64 / "src/audio/boxing_gym_native_audio_pages.h").read_text()
        pages = audio.read_gym_pages(source)
        raw = b"".join(bytes([i]) * n for i, (_, n) in enumerate(pages))
        self.assertEqual(len(raw), 607808)

        class Encoder:
            @staticmethod
            def block(data, capacity):
                return data[:17]

        with tempfile.TemporaryDirectory() as work:
            folder = Path(work)
            header = folder / "blocks.h"
            asset = folder / "gym-native-audio.bin"
            asset.write_bytes(raw[:-1])
            with self.assertRaisesRegex(ValueError, "does not cover"):
                cart64_fmv.pack_gym_pages(folder, Encoder(), header)
            asset.write_bytes(raw)
            saved = cart64_fmv.pack_gym_pages(folder, Encoder(), header)
            packed = asset.read_bytes()
            self.assertEqual(saved, len(raw) - 32 * len(pages))
            for i, (start, _) in enumerate(pages):
                self.assertIn(f"{{{start // 16}, 17, {i * 32}}}", header.read_text())
                self.assertEqual(packed[i * 32 : (i + 1) * 32], bytes([i]) * 17 + bytes(15))

    def test_pages_hold_sixteen_aligned_frames(self):
        frames = (40, 16, 17, 1, 2, 3, 33)
        data, header = audio.pack_gym(gym_trace(frames))
        pages = audio.read_gym_pages(header)
        self.assertEqual(len(pages), sum((count + 15) // 16 for count in frames))
        location = 0
        for start, size in pages:
            self.assertEqual((start, start % 16, size % 16), (location, 0, 0))
            offsets = struct.unpack_from(">16H", data, start)
            used = [offset for offset in offsets if offset]
            self.assertEqual(used[0], audio.GYM_PAGE_HEADER)
            for offset in used:
                self.assertEqual(offset % 4, 0)
                (words,) = struct.unpack_from(">H", data, start + offset + 80)
                self.assertLessEqual(offset + audio.GYM_RECORD_BYTES + 4 * words, size)
            location += size
        self.assertEqual(location, len(data))

    def test_the_track_table_lists_temple_before_gym(self):
        _, header = audio.pack_gym(gym_trace((1,) * 7))
        table = header.split("boxing_gym_tracks[]", 1)[1]
        keys = re.findall(r"\{0x([0-9a-f]{6}),", table)
        self.assertEqual(keys, [*audio.GYM_STREAMS[3:], *audio.GYM_STREAMS[:3]])

    def test_the_streams_must_come_in_the_asset_order(self):
        trace = gym_trace((1,) * 7)
        record = 22 + audio.GYM_RECORD_BYTES + 4
        with self.assertRaises(AssertionError):
            audio.pack_gym(trace[record : 2 * record] + trace[:record] + trace[2 * record :])

    def test_the_tracked_directory_has_the_generated_layout(self):
        tracked = (N64 / "src/audio/boxing_gym_native_audio_pages.h").read_text()
        _, header = audio.pack_gym(gym_trace((1,) * 7))
        self.assertEqual(tracked.split("static constexpr")[0], header.split("static constexpr")[0])


@unittest.skipUnless(importlib.util.find_spec("numpy"), "needs numpy")
class LogPcmCodeTest(unittest.TestCase):
    def test_the_code_is_symmetric_and_reproduces_its_levels(self):
        table, encode = audio.codec()
        self.assertEqual(len(table), 256)
        self.assertEqual(list(table[:128]), [-value for value in table[128:]])
        self.assertEqual(list(table[encode(table)]), list(table))
        header = audio.logpcm_table_header(table)
        self.assertIn(",32767,\n0,-6,", header)
        self.assertTrue(header.endswith(",-32767\n};\n"))


class ManifestTest(unittest.TestCase):
    def test_the_bundle_pins_both_narrations_and_every_member(self):
        entry = json.loads(playable_assets.MANIFEST.read_text())["assets.dfs"]
        self.assertEqual(len(playable_assets.accepted(entry)), 2)
        members = entry["members"]
        self.assertIn(bundle.VOICE, members)
        self.assertEqual(
            sorted(name[7:-4] for name in members if name.startswith("logpcm/")),
            sorted(audio.LOGPCM_STREAMS),
        )
        for name in (*bundle.COPIED, *bundle.COMPRESSED, *bundle.REPACKED):
            self.assertIn(name, members)

    def test_the_voice_packer_takes_the_narration_provenance_records(self):
        provenance = json.loads((ROOT / "content/audio/ultra64/provenance.json").read_text())
        packer = (N64 / "tools/pack_ultra64_voice.py").read_text()
        (approved,) = re.findall(r'^APPROVED_SHA256 = "([0-9a-f]{64})"$', packer, re.M)
        self.assertEqual(approved, provenance["runtime_sha256"])

    def test_a_table_has_one_digest(self):
        entry = {"sha256": "a"}
        self.assertEqual(playable_assets.accepted(entry), {"a"})


class DecoderHooksTest(unittest.TestCase):
    def test_each_hook_has_one_place_in_the_decoder(self):
        source = (ROOT / "third_party/dcs/DCSDecoderNative.cpp").read_text()
        for mark, _ in bundle.DCS_HOOKS:
            self.assertEqual(source.count(mark), 1, mark)


if __name__ == "__main__":
    unittest.main()
