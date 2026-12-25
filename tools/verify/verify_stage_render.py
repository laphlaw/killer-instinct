#!/usr/bin/env python3
"""Compare native Mac or N64 renderer image hashes with the original private KI disk decoder.

Use the standalone ki-stage-check.z64 build and pass its emulator log. No retail image
data is copied into the report. NumPy is required for this offline check only.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "assets"))
from verification_paths import verification_directory
import arcade_ram
import argparse
import hashlib
from functools import lru_cache
import json
from pathlib import Path
import re
import struct
import csv
import ctypes
import subprocess
import tempfile

import numpy as np
from build_flat_stage_cache import source_bundle, STAGES, LAYOUTS, WIDTH, HEIGHT, PIXELS


def verify_fight_edge(reference, baseline, report):
    """Original01314..0136c post-draw owner, separate from cache/hash acceptance."""

    def sha(p):
        return hashlib.sha256(p.read_bytes()).hexdigest()

    # Assert the actual observed code, including both stage exceptions and the
    # 2+4+8-byte stores at byte626 in each640-byte row. Never infer a crop from PNGs.
    ram = (reference / "baseline-ram.bin").read_bytes()
    code = {
        0x1318: 0x90426238,
        0x131C: 0x24010005,
        0x1320: 0x10410013,
        0x1324: 0x24010006,
        0x1328: 0x10410011,
        0x133C: 0x24420272,
        0x1354: 0x240400F0,
        0x135C: 0xA4400000,
        0x1360: 0xAC400002,
        0x1364: 0xFC400006,
        0x1368: 0x1480FFFB,
        0x136C: 0x24420280,
    }
    assert all(struct.unpack_from("<I", ram, at)[0] == word for at, word in code.items())
    originals = list(csv.DictReader((baseline / "walk-forward.csv").open()))
    observed = list(csv.DictReader((reference / "walk-forward.csv").open()))
    assert len(originals) == len(observed) == 181
    fields = list(originals[0])
    assert all(a[k] == b[k] for a, b in zip(originals, observed) for k in fields)
    for suffix in ("-actors.csv", "-attacks.csv"):
        assert (reference / ("walk-forward" + suffix)).read_bytes() == (
            baseline / ("walk-forward" + suffix)
        ).read_bytes()
    # Both actual ports use six attacks then Up/Down/Left/Right;
    # row input is for the next tick, as in the unchanged baseline observer.
    ports = 0
    for tick in range(1, 181):
        prev = observed[tick - 1]
        for player in (1, 2):
            p = f"p{player}_"
            held = (
                int(prev[p + "attack_mask"])
                | (int(prev[p + "up"]) << 6)
                | (int(prev[p + "down"]) << 7)
                | ((int(prev[p + "direction"]) == -1) << 8)
                | ((int(prev[p + "direction"]) == 1) << 9)
            )
            assert ((~int(observed[tick]["port" + str(player)])) & 1023) == held
            ports += 1
    root = Path(__file__).resolve().parents[2]
    trials = []

    def rgba(p):
        return (((p & 31) << 11) | ((p & 0x3E0) << 1) | ((p >> 9) & 0x3E) | 1).astype("uint16")

    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        source = work / "edge.c"
        source.write_text(
            '#include "platform/desktop/game/stage.h"\nvoid check(uint16_t*p,unsigned s){ki_stage_finish_frame(p,s);}\n'
        )
        so = work / "edge.so"
        subprocess.run(
            [
                "cc",
                "-std=c11",
                "-O2",
                "-shared",
                "-fPIC",
                "-I" + str(root / "platform/desktop/game"),
                "-I" + str(root / "platform/desktop/macos"),
                "-I" + str(root),
                str(source),
                "-o",
                str(so),
            ],
            check=True,
        )
        native = ctypes.CDLL(str(so))
        native.check.argtypes = [ctypes.c_void_p, ctypes.c_uint]
        for tick in (1, 25, 26, 27, 40, 60):
            stem = reference / f"walk-forward-{tick}-edge"
            before = np.fromfile(str(stem) + "-before.bin", dtype="<u2")
            after = np.fromfile(str(stem) + "-after.bin", dtype="<u2")
            assert before.size == after.size == PIXELS
            assert np.array_equal(
                before.reshape(240, 320)[:, :313], after.reshape(240, 320)[:, :313]
            )
            assert not np.any(after.reshape(240, 320)[:, 313:])
            pixels = rgba(before)
            native.check(pixels.ctypes.data, 3)
            assert np.array_equal(pixels, rgba(after)), tick
            # These are source-instruction branch checks with supplied stage5/6,
            # not natural whole-stage captures. App negatives are separate.
            for stage in (5, 6):
                unchanged = rgba(before)
                native.check(unchanged.ctypes.data, stage)
                assert np.array_equal(unchanged, rgba(before)), (tick, stage)
            trials.append(
                dict(
                    tick=tick,
                    original_sha256=sha(Path(str(stem) + "-after.bin")),
                    compared_pixels=PIXELS,
                    mismatches=0,
                    removed_nonzero_pixels=int(np.count_nonzero(before.reshape(240, 320)[:, 313:])),
                )
            )
    result = dict(
        passed=True,
        scope="Six natural Glacius post-draw brackets and source-instruction stage5/6 branch checks; not scratch sampling or whole-scene fidelity",
        source_code_assertions=len(code),
        unchanged_replay_fields=len(fields) * 181,
        unchanged_actor_attack_traces=True,
        actual_port_checks=ports,
        natural_pixels=PIXELS * len(trials),
        branch_negative_pixels=PIXELS * len(trials) * 2,
        trials=trials,
        reference=str(reference),
        baseline=str(baseline),
        code_sha256=sha(root / "platform/desktop/game/stage.h"),
    )
    report.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


def fnv(pixels):
    value = 2166136261
    for byte in pixels.astype(">u2").tobytes():
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return f"{value:08x}"


def verify(disk, log, report, stage="glacius", ram_path=None, street_mvp_guard=False):
    assert not street_mvp_guard or stage == "street", "MVP guard comparison applies only to Street"
    bundle, pointers = source_bundle(disk, stage)
    label = stage.title()
    bank = np.frombuffer(bundle, dtype="<u2", count=8 * PIXELS, offset=pointers[0])
    block = np.arange(4)[:, None] * WIDTH + np.arange(4)
    indices = np.arange(PIXELS).reshape(HEIGHT, WIDTH)
    metadata = pointers[1]
    motion_count = struct.unpack_from(">I", bundle, metadata + 8)[0]
    offsets = struct.unpack_from(f">{motion_count}I", bundle, metadata + 12)
    frame_count = LAYOUTS.get(stage, (100, 99, 92))[0]
    assert motion_count == LAYOUTS.get(stage, (100, 99, 92))[1]
    # Independent original table, not the native catalog or emitted cache.
    source_ids = dict(
        glacius=3,
        castle=1,
        gym=0,
        temple=10,
        statue=11,
        factory=12,
        lava=14,
        catwalk=15,
        ruins=4,
        skull=13,
        street=2,
    )
    ram_path = ram_path or arcade_ram.MAIN
    ram = ram_path.read_bytes()
    arcade_ram.check_main(ram)
    divisor = struct.unpack_from("<H", ram, 0xE424 + source_ids[stage] * 2)[0]
    limit = motion_count * 8

    def normalized(scroll):
        return scroll % limit if source_ids[stage] == 13 else min(scroll, limit)

    def rgba(p):
        p = p.astype("uint32")
        return (((p & 31) << 11) | ((p & 0x3E0) << 1) | ((p >> 9) & 0x3E) | 1).astype("uint16")

    def average(a, b):
        return (((a.astype("uint32") + 0x421) & 0x7BDE) + (b.astype("uint32") & 0x7BDE)) >> 1

    @lru_cache(maxsize=100)
    def coarse(index):
        assert 0 <= index < frame_count
        at = pointers[index + 2]
        flag, key = struct.unpack_from("<hh", bundle, at)
        assert flag in (-1, 0) and 0 <= key < 8
        if flag < 0:
            return bank[key * PIXELS : (key + 1) * PIXELS].reshape(HEIGHT, WIDTH)
        words = np.frombuffer(bundle, dtype="<u4", count=2700, offset=at + 4)
        bits = np.unpackbits(words.astype(">u4").view("uint8")).reshape(4800, 18)
        refs = (bits * (1 << np.arange(17, -1, -1))).sum(axis=1).astype("int64")
        pixels = bank[key * PIXELS + refs[:, None, None] + block]
        return pixels.reshape(60, 80, 4, 4).transpose(0, 2, 1, 3).reshape(HEIGHT, WIDTH)

    @lru_cache(maxsize=100)
    def plane_hashes(index):
        pixels = coarse(index)
        flat = pixels.ravel()
        following = flat[np.minimum(np.arange(PIXELS) + 1, PIXELS - 1)]
        return {"raw": fnv(rgba(pixels)), "half": fnv(rgba(average(flat, following)))}

    @lru_cache(maxsize=793)
    def warp_hash(scroll):
        if source_ids[stage] == 2 and scroll >= 800:
            raise ValueError(
                "Original stage2 descriptor100 is invalid; input800 has no accepted source-format renderer oracle"
            )
        index, fraction = divmod(scroll, 8)
        pixels = coarse(index)
        if not fraction:
            return fnv(rgba(pixels))
        motion = np.frombuffer(
            bundle, dtype="int8", count=1200, offset=metadata + offsets[index]
        ).reshape(30, 40)
        shift = np.repeat(np.repeat((motion.astype("int32") * fraction) >> 3, 8, 0), 8, 1)
        source = indices + (shift >> 1)
        a = pixels.ravel()[np.clip(source, 0, PIXELS - 1)]
        b = pixels.ravel()[np.clip(source + (shift & 1), 0, PIXELS - 1)]
        return fnv(rgba(np.where(shift & 1, average(a, b), a)))

    frames, scrolls, boundaries, cameras = set(), set(), set(), set()
    guard_checks = []
    for line in log.read_text(errors="replace").splitlines():
        if match := re.search(
            label + r" verify frame=(\d+) raw=([0-9a-f]{8}) half=([0-9a-f]{8})", line
        ):
            frame, raw, half = match.groups()
            frame = int(frame)
            expected = plane_hashes(frame)
            assert raw == expected["raw"], f"Frame {frame} raw: {raw} != {expected['raw']}"
            assert half == expected["half"], f"Frame {frame} half: {half} != {expected['half']}"
            frames.add(frame)
        if match := re.search(label + r" verify scroll=(\d+) warped=([0-9a-f]{8})", line):
            scroll, actual = match.groups()
            scroll = int(scroll)
            expected = warp_hash(scroll)
            assert actual == expected, f"Scroll {scroll}: {actual} != {expected}"
            scrolls.add(scroll)
        if match := re.search(
            label + r" verify (boundary|camera)=(-?\d+) mapped=(\d+) warped=([0-9a-f]{8})", line
        ):
            kind, value, mapped, actual = match.groups()
            value, mapped = int(value), int(mapped)
            # Original signed camera division truncates toward zero; the later
            # stage13 divu sees the quotient as an unsigned32 value.
            quotient = (
                (abs(value) // divisor) * (-1 if value < 0 else 1) if kind == "camera" else value
            )
            expected_scroll = normalized(quotient & 0xFFFFFFFF)
            if street_mvp_guard and expected_scroll >= 800:
                # Retain the source800 discrepancy. This only verifies the native
                # defensive policy and source799 pixels, not original equivalence.
                assert expected_scroll == 800 and mapped == 799, (
                    kind,
                    value,
                    mapped,
                    expected_scroll,
                )
                assert actual == warp_hash(799), (kind, value, actual)
                guard_checks.append(
                    dict(
                        kind=kind,
                        input=value,
                        original_mapped=800,
                        native_mapped=799,
                        source799_pixels_exact=True,
                    )
                )
            else:
                assert mapped == expected_scroll, (kind, value, mapped, expected_scroll)
                assert actual == warp_hash(expected_scroll), (kind, value, actual)
            (boundaries if kind == "boundary" else cameras).add(value)
    required_frames = {
        0,
        1,
        frame_count // 4,
        frame_count // 2,
        frame_count * 3 // 4,
        frame_count - 2,
        frame_count - 1,
    }

    required_scrolls = {
        frame * 8 + fraction
        for frame in required_frames
        if frame < motion_count
        for fraction in range(1, 8)
    }
    assert frames >= required_frames, f"Missing coarse checks: {sorted(required_frames - frames)}"
    assert scrolls >= required_scrolls, f"Missing warp checks: {sorted(required_scrolls - scrolls)}"
    required_boundaries = {0, 1, limit - 1, limit, limit + 1, limit * 2 - 1, limit * 2}
    if stage in LAYOUTS:
        assert boundaries >= required_boundaries, "Missing source clamp/modulo boundaries"
        required_cameras = {v * divisor + divisor - 1 for v in required_boundaries}
        if source_ids[stage] == 13:
            required_cameras |= {-1, -divisor, -divisor * limit - 1, -2147483648}
        assert cameras >= required_cameras, "Missing camera division boundaries"
    result = {
        "stage": stage,
        "source_bundle_sha256": STAGES[stage][2],
        "retained_descriptors": frame_count,
        "retained_motion_maps": motion_count,
        "original_camera_divisor": divisor,
        "original_scroll_mode": "modulo" if source_ids[stage] == 13 else "inclusive clamp",
        "source_ram_sha256": hashlib.sha256(ram).hexdigest(),
        "boundary_inputs": sorted(boundaries),
        "camera_inputs": sorted(cameras),
        "coarse_frames": sorted(frames),
        "fractional_scrolls": sorted(scrolls),
        "coarse_planes_checked": 2 * len(frames),
        "fractional_views_checked": len(scrolls),
        "all_hashes_match": True,
        "border_convention": "Whole-image clamping; separate arcade scratch-edge repair excluded",
    }
    if stage == "street":
        assert street_mvp_guard and len(guard_checks) == 8, (
            "Street requires all eight explicit provisional guard comparisons"
        )
        assert 191993 in cameras, "Missing accepted original ordinary camera endpoint"
        result.update(
            native_scroll_mode="provisional last-valid-view guard799",
            original_boundary_equivalence=False,
            provisional_guard_checks=guard_checks,
            scope="Source-format valid views and native defensive guard only; original input800/camera/world/edge/scene acceptance remains open",
        )
    report.write_text(json.dumps(result, indent=2) + "\n")
    print(
        f"Exact renderer pixels: {2 * len(frames)} coarse planes and {len(scrolls)} fractional views matched."
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path, nargs="?")
    parser.add_argument("--stage", choices=STAGES, default="glacius")
    parser.add_argument("--disk", type=Path, default=arcade_ram.DISK)
    parser.add_argument("--ram", type=Path, help="Pinned original RAM for stage divisor table")
    parser.add_argument(
        "--report",
        type=Path,
        default=verification_directory(Path(__file__).resolve().parents[2])
        / "glacius-render-verification.json",
    )
    parser.add_argument(
        "--street-mvp-guard",
        action="store_true",
        help="Compare explicit provisional Street guard799 separately; does not accept original input800",
    )
    parser.add_argument(
        "--fight-edge-reference",
        type=Path,
        help="Verify original ordinary fight post-draw edge owner; separate from source-format cache checks",
    )
    parser.add_argument(
        "--fight-edge-baseline",
        type=Path,
        help="Private directory of captured Sabrewulf fight frames; required with --fight-edge-reference",
    )
    args = parser.parse_args()
    if args.fight_edge_reference:
        if args.log or args.street_mvp_guard:
            parser.error("Choose fight-edge brackets or source-format cache verification")
        if not args.fight_edge_baseline:
            parser.error("--fight-edge-reference requires --fight-edge-baseline")
        verify_fight_edge(args.fight_edge_reference, args.fight_edge_baseline, args.report)
    else:
        if not args.log:
            parser.error("A renderer log is required for source-format cache verification")
        verify(args.disk, args.log, args.report, args.stage, args.ram, args.street_mvp_guard)
