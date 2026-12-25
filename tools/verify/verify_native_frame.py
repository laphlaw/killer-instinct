#!/usr/bin/env python3
"""Compare actual native C sprite/shadow compositor with original-RAM Python oracle.

Uses original-disk stage decoder as the starting framebuffer. Host adaptation
only changes libdragon I/O/cache stubs and big-endian asset word representation.
It does not replace or restate the native drawing/preparation algorithms.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "assets"))
from arcade_inputs import require_directory
import arcade_ram
from core_paths import core_path
import argparse
import ctypes as C
import hashlib
import json
import pathlib
import re
import struct
import subprocess
import sys
import tempfile
import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[2]
from decode_fighters import decode, blend, BASE
from decode_glow import additive, effect_pixels


def stage_decoder(name="glacius", disk=None):
    return flat_stage_decoder(name, disk)


def flat_stage_decoder(name, disk=None):
    """Reuse source_bundle and the source-qualified coarse/warp equations from
    verify_stage_render.py; no emitted N64 cache supplies the starting pixels.
    The existing whole-image scratch-edge clamp limitation is retained.
    """
    from functools import lru_cache
    from types import SimpleNamespace
    from build_flat_stage_cache import source_bundle

    bundle, pointers = source_bundle(disk or arcade_ram.DISK, name)
    allpix = np.frombuffer(bundle[: len(bundle) // 2 * 2], dtype="<u2")
    block = np.arange(4)[:, None] * 320 + np.arange(4)

    @lru_cache(maxsize=100)
    def coarse(index):
        at = pointers[index + 2]
        flag, key = struct.unpack_from("<hh", bundle, at)
        assert flag in (-1, 0) and 0 <= key < 8
        base = pointers[0] // 2 + key * 76800
        if flag < 0:
            return allpix[base : base + 76800].reshape(240, 320)
        words = np.frombuffer(bundle, dtype="<u4", count=2700, offset=at + 4)
        bits = np.unpackbits(words.astype(">u4").view("uint8")).reshape(4800, 18)
        refs = (bits * (1 << np.arange(17, -1, -1))).sum(axis=1).astype("int64")
        pixels = allpix[base + refs[:, None, None] + block]
        return pixels.reshape(60, 80, 4, 4).transpose(0, 2, 1, 3).reshape(240, 320)

    metadata = pointers[1]
    count = struct.unpack_from(">I", bundle, metadata + 8)[0]
    offsets = struct.unpack_from(f">{count}I", bundle, metadata + 12)

    def fractional(scroll):
        index, fraction = divmod(scroll, 8)
        pixels = coarse(index)
        if not fraction:
            return pixels
        motion = np.frombuffer(
            bundle, dtype="int8", count=1200, offset=metadata + offsets[index]
        ).reshape(30, 40)
        shift = np.repeat(np.repeat((motion.astype("int32") * fraction) >> 3, 8, 0), 8, 1)
        positions = np.arange(76800).reshape(240, 320) + (shift >> 1)
        a = pixels.ravel()[np.clip(positions, 0, 76799)].astype("uint32")
        b = pixels.ravel()[np.clip(positions + (shift & 1), 0, 76799)].astype("uint32")
        average = (((a + 0x421) & 0x7BDE) + (b & 0x7BDE)) >> 1
        return np.where(shift & 1, average, a).astype("uint16")

    return SimpleNamespace(fractional=fractional, bundle_sha256=hashlib.sha256(bundle).hexdigest())


def original_groups(ram):
    result = {}
    for player, base in enumerate([0x880B1400, 0x88331000]):
        for group in range(2):
            offset = base - BASE
            count = ram[offset + 2]
            size = struct.unpack_from("<I", ram, offset + 4)[0]
            addresses = []
            for frame in range(1, count + 1):
                relative = struct.unpack_from("<I", ram, offset + 4 + frame * 4)[0]
                addresses.append(addresses[-1] if relative == size else base + relative)
            result[player, group] = addresses
            base += size
    return result


def original_shadow_limit(ram, player, group, frame):
    table = struct.unpack_from("<I", ram, 0x88D84 + [2, 6][player] * 4)[0]
    base = struct.unpack_from("<I", ram, table - BASE + group * 4)[0]
    count = ram[base - BASE + 2]
    frame = min(max(frame, 1), count)
    nextoff = struct.unpack_from("<I", ram, base - BASE + (8 + frame * 4 if frame < count else 4))[
        0
    ]
    return base + nextoff - 5


def shadow_oracle(image, ram, address, actor, source_limit=None):
    worldx, screenx, screeny, face, _, _ = actor
    p = address - BASE
    ox, oy, _, height = struct.unpack_from("<hhhh", ram, p)
    p += 8
    yy = ((screeny >> 8) << 4) + 2048 + (((oy - 4) * 2048) >> 12) * 2048
    shear = ((worldx >> 8) - 400) * 256
    xx = ((screenx >> 8) << 4) + 2048 - face * ox * 4096 + (((yy & 4095) * shear) >> 16)
    phase, y, source, xacc = ((yy & 4095) ^ 4095) + 4096, yy >> 12, 0, xx << 4
    while source < height:
        phase -= 4096
        while phase <= 4095:
            if source >= height:
                return
            row = ram[p : p + ram[p]]
            p += ram[p]
            source += 1
            phase += 1024
        if source_limit is not None and p - len(row) + 1 >= source_limit - BASE:
            return
        q, x = 1, xacc >> 16
        while q < len(row):
            _, skip, raw_count = row[q : q + 3]
            count = raw_count
            x += face * skip
            # 11548..1157c clips the positive span before its neighbor writes.
            # Passive Cinder brackets now establish the row-boundary writes;
            # preserve their linear addresses instead of clipping each edge.
            if face > 0:
                if x < 0 < x + count:
                    count, x = x + count, 0
                if 0 <= x < 320 < x + count:
                    count = 320 - x
            # Arcade 0x880114f4–0x88011504 mirrored right clipping adjusts
            # both the visible span and the cursor used by subsequent runs.
            if face < 0 and x >= 320 and x - count < 320:
                count, x = 320 - (x - count), 319
            elif face < 0 and 0 <= x < 320 and x - count < -1:
                count = x + 1
            if 0 <= x < 320:
                for offset, half in (
                    [(-1, False)] + [(i, True) for i in range(count)] + [(count, False)]
                ):
                    sx = x + face * offset
                    index = y * 320 + sx
                    visible = (
                        (0 <= sx < 320 and 0 <= y < 240) if half else (0 <= index < image.size)
                    )
                    if visible:
                        value = int(image.flat[index])
                        image.flat[index] = (
                            (value & 0x7BDE) >> 1 if half else value - ((value & 0x739C) >> 2)
                        )
            # Original mirrored same-doubleword three-pixel fast path reuses
            # the first half-darkened pixel for the third (0x880117cc..117fc).
            if face < 0 and count == 3 and x % 4 == 3 and 2 <= x < 320 and 0 <= y < 240:
                image[y, x - 2] = image[y, x]
            x += face * count
            q += 3 + raw_count
        y -= 1
        xacc += shear


def source_body_runs(ram, address, palette):
    """Retain original run order/colors, including edges lost by raster flattening."""
    cursor = address - BASE + 8
    height = struct.unpack_from("<H", ram, address - BASE + 6)[0]
    runs = []
    for row in range(height):
        end = cursor + ram[cursor]
        cursor += 1
        x = 0
        while cursor < end:
            flags, skip, count = ram[cursor : cursor + 3]
            x += skip
            colors = [
                struct.unpack_from("<H", ram, 0x90100 + palette * 256 + index)[0] & 32767
                for index in ram[cursor + 3 : cursor + 3 + count]
            ]
            runs.append((row, x, flags, colors))
            x += count
            cursor += count + 3
        assert cursor == end
    return runs


def sprite_oracle(image, frame, actor):
    _, sx, sy, face, _, _ = actor
    if "source_runs" in frame:
        # Original unscaled 10dc4/11004 and 112d4: clip whole runs first.
        # Near-side clipping removes the leading blend; far-side clipping
        # removes the trailing blend. Other edges use linear addresses.
        origin = ((sx >> 8) + 128) // 256 - face * (frame["origin_x"] - 1)
        bottom = ((sy >> 8) + 128) // 256 + frame["origin_y"]
        clipped = (
            (origin < 0 or origin + frame["raw_width"] > 320)
            if face > 0
            else (origin >= 320 or origin - frame["raw_width"] < 0)
        )

        def put(x, y, color, coverage):
            index = y * 320 + x
            if 0 <= index < image.size:
                image.flat[index] = blend(color, int(image.flat[index]), coverage)

        for row, offset, flags, colors in frame["source_runs"]:
            y = bottom - row
            if not 0 <= y < 240:
                continue
            start = origin + face * offset
            end = start + face * len(colors)
            visible = [
                (start + face * i, color)
                for i, color in enumerate(colors)
                if (0 <= start + face * i < (321 if clipped and face < 0 else 320))
                and not (clipped and face < 0 and start + face * i == 0)
            ]
            if not visible:
                continue
            leading = (flags >> 1) & 3
            if leading and (not clipped or (start > 0 if face > 0 else start < 320)):
                put(start - face, y, colors[0], leading)
            for x, color in visible:
                put(x, y, color, 4)
            trailing = (flags >> 4) & 3
            if trailing and (not clipped or 0 < end < 320):
                put(end, y, colors[-1], trailing)
        return
    left = ((sx >> 8) + 128) // 256 - face * frame["origin_x"]
    top = ((sy >> 8) + 128) // 256 + frame["origin_y"] - frame["height"] + 1
    for yy in range(frame["height"]):
        y = top + yy
        if not 0 <= y < 240:
            continue
        for xx in range(frame["width"]):
            x = left + face * xx
            coverage = frame["coverage"][yy * frame["width"] + xx]
            if coverage and 0 <= x < 320:
                image[y, x] = blend(
                    frame["colors"][yy * frame["width"] + xx], int(image[y, x]), coverage
                )
    for xx, yy, color, coverage in frame["overlays"]:
        x, y = left + face * xx, top + yy
        if 0 <= x < 320 and 0 <= y < 240:
            image[y, x] = blend(color, int(image[y, x]), coverage)


def glow_oracle(image, ram, actor):
    _, sx, sy, face, group, frame = actor
    if group != 1:
        return
    ox, oy, _, _, pixels = effect_pixels(ram, frame)
    left = ((sx >> 8) + 128) // 256 - face * ox
    bottom = ((sy >> 8) + 128) // 256 + oy
    for dx, row, color in pixels:
        x, y = left + face * dx, bottom - row
        if 0 <= x < 320 and 0 <= y < 240:
            image[y, x] = additive(color, int(image[y, x]))


def rgba5551(bgr):
    v = bgr.astype(np.uint32)
    return (((v & 31) << 11) | ((v & 992) << 1) | ((v >> 9) & 62) | 1).astype(np.uint16)


def scenarios(groups):
    ground = 14087319
    layouts = [
        ("initial", 241, [(43008, 3923362, ground, 1), (92160, 16910032, ground, -1)]),
        (
            "contact",
            241,
            [(60000, 125 * 65536 + 32768, ground, 1), (76000, 190 * 65536 + 32767, ground, -1)],
        ),
        (
            "mirrored",
            241,
            [(76000, 190 * 65536 + 32768, ground, -1), (60000, 125 * 65536 + 32767, ground, 1)],
        ),
        (
            "left-edge",
            0,
            [(-33210, -8 * 65536 + 32768, ground, 1), (-18082, 62 * 65536, ground, -1)],
        ),
        (
            "right-edge",
            792,
            [(240798, 257 * 65536, ground, 1), (255929, 326 * 65536 + 32766, ground, -1)],
        ),
        (
            "vertical-clip",
            407,
            [(43008, 90 * 65536, -2 * 65536, 1), (92160, 230 * 65536, 260 * 65536, -1)],
        ),
    ]
    for name, scroll, layout in layouts:
        for player, group in groups:
            for slot in range(1, len(groups[player, group]) + 1):
                actors = [list(layout[0]) + [0, 6], list(layout[1]) + [0, 3]]
                actors[player][4:] = [group, slot]
                yield dict(
                    name=f"{name}-p{player + 1}-g{group}-f{slot}", scroll=scroll, actors=actors
                )


def captured_scenarios(path):
    pattern = re.compile(
        r"KI_FRAME_CHECK tick=(\d+) scroll=(\d+) a0=([\d,-]+) a1=([\d,-]+) fnv=([0-9a-fA-F]+) bytes=153600"
    )
    text = path.read_text()
    matches = list(pattern.finditer(text))
    assert matches, f"No complete native framebuffer checks in {path}"
    for index, match in enumerate(matches):
        tick, scroll, a0, a1, fnv = match.groups()
        # main logs this completed frame's KI row after its hash. Tick numbers
        # repeat across resets; searching the whole capture by tick can select
        # a different match. Never cross the next framebuffer marker.
        end = matches[index + 1].start() if index + 1 < len(matches) else len(text)
        following = re.search(r"^KI frame=.*$", text[match.end() : end], re.MULTILINE)
        row = (
            {k: int(v) for k, v in re.findall(r"(\w+)=(-?[\d]+)", following[0])}
            if following
            else None
        )
        yield dict(
            name=f"emulator-{index}-tick{tick}",
            tick=int(tick),
            scroll=int(scroll),
            actors=[list(map(int, a0.split(","))), list(map(int, a1.split(",")))],
            captured_fnv=int(fnv, 16),
            captured_telemetry=row,
        )


def fnv1a(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--reference-dir", type=pathlib.Path, help="Root of the saved arcade captures")
    ap.add_argument("--disk", type=pathlib.Path, help="Private extracted arcade disk image")
    ap.add_argument(
        "--fighter-assets",
        type=pathlib.Path,
        default=ROOT / "build/fighter-stream-evidence",
        help="Generated fighter-stream.bin and fighter-effects.bin directory",
    )
    ap.add_argument(
        "--report",
        type=pathlib.Path,
        default=ROOT / "build/reference/native-frame-verification.json",
    )
    ap.add_argument(
        "--native-log",
        type=pathlib.Path,
        help="Validate real N64-emulator framebuffer hashes logged by platform/n64/tests/native_frame_check.h",
    )
    ap.add_argument(
        "--rom", type=pathlib.Path, help="Record the exact ROM used for a captured emulator check"
    )
    ap.add_argument(
        "--stage",
        choices=[
            "glacius",
            "catwalk",
            "gym",
            "temple",
            "factory",
            "lava",
            "castle",
            "statue",
            "ruins",
            "skull",
            "street",
        ],
        default="glacius",
        help="Original disk starting framebuffer; Flat captures retain all movement-only HUD gates",
    )
    ap.add_argument(
        "--lab-hud",
        action="store_true",
        help="Captured current-core movement lab includes full-health TJ/Fulgore HUD after actors; requires --native-log",
    )
    args = ap.parse_args()
    if args.lab_hud and not args.native_log:
        ap.error("--lab-hud requires --native-log")
    reference_dir = require_directory(
        ap, args.reference_dir, "--reference-dir", "ARCADE_REFERENCE_DIR"
    )
    ram_path = reference_dir / "native-milestone/ram.bin"
    args.report.parent.mkdir(parents=True, exist_ok=True)
    ram = ram_path.read_bytes()
    blob_path = args.fighter_assets / "fighter-stream.bin"
    blob = blob_path.read_bytes()
    glow = (args.fighter_assets / "fighter-effects.bin").read_bytes()
    groups = original_groups(ram)
    decoded = {}
    for (player, _), addresses in groups.items():
        for address in addresses:
            frame = decode(ram, address, [7, 32][player])
            # Preserve source run clipping/order, as the wider stream checker
            # already does. Flattened pixels lose valid edge-blend provenance.
            frame["source_runs"] = source_body_runs(ram, address, [7, 32][player])
            decoded[player, address] = frame
    stage = stage_decoder(args.stage, args.disk or reference_dir / "kinst.raw")
    stage_id = {
        "glacius": 3,
        "catwalk": 15,
        "gym": 0,
        "temple": 10,
        "factory": 12,
        "lava": 14,
        "castle": 1,
        "statue": 11,
        "ruins": 4,
        "skull": 13,
        "street": 2,
    }[args.stage]
    report = {
        "validation": "Actual native C compositor on host versus independent original-RAM Python compositor",
        "native_sources": {
            str(ROOT / name): hashlib.sha256((ROOT / name).read_bytes()).hexdigest()
            for name in [
                "core/render/fighters.c",
                "core/effects/shadow_draw.h",
                "core/effects/glow_draw.h",
                "core/generated/fighter_stream_data.h",
            ]
        },
        "fighter_asset_sha256": hashlib.sha256(blob).hexdigest(),
        "glow_asset_sha256": hashlib.sha256(glow).hexdigest(),
        "ram_sha256": hashlib.sha256(ram).hexdigest(),
        "source_stage": args.stage,
        "source_stage_id": stage_id,
        "source_bundle_sha256": getattr(stage, "bundle_sha256", None),
        "cases": [],
        "limitations": [
            "Host execution; no N64 RDRAM cache, cartridge DMA or GPU synchronization is tested.",
            "Stage starting pixels use the independent disk decoder with documented outer-edge clamp approximation.",
            "Sprite Python decoder is shared with asset generation; this validates native preparation/compositing against its output.",
            "Original-MAME movement and far-attack validation is separate; all279 captured regions match after reproducing original shadow quirks.",
            "These legacy scenarios and eight historical native captures cover walking; expanded crouch/jump/attack evidence is in fighter-stream-verification.json and action-screenshot-verification.json.",
        ],
    }
    with tempfile.TemporaryDirectory(prefix="ki-native-frame-") as temporary:
        library = pathlib.Path(temporary) / "compositor.so"
        subprocess.run(
            [
                "cc",
                "-std=c11",
                "-O2",
                "-ffp-contract=off",
                "-shared",
                "-fPIC",
                "-I" + str(ROOT / "tests/render"),
                "-I" + str(ROOT),
                str(ROOT / "tests/render/stream_compositor.c"),
                str(core_path(ROOT, "animation.c")),
                "-lm",
                "-o",
                str(library),
            ],
            check=True,
        )
        native = C.CDLL(str(library))
        native.ki_host_compositor_init.argtypes = [C.c_void_p, C.c_uint, C.c_void_p, C.c_uint]
        native.ki_host_compositor_draw.argtypes = [C.c_void_p, C.c_void_p]
        blob_buffer = C.create_string_buffer(blob)
        glow_buffer = C.create_string_buffer(glow)
        native.ki_host_compositor_init(blob_buffer, len(blob), glow_buffer, len(glow))
        hud_native = None
        if args.lab_hud:
            # Older captures bracketed actors only. The current main hashes after
            # HUD. Preserve the independent actor oracle and explicitly compose
            # the existing source-qualified HUD for this neutral movement lab.
            hud_library = pathlib.Path(temporary) / "hud.so"
            subprocess.run(
                [
                    "cc",
                    "-std=c11",
                    "-O2",
                    "-shared",
                    "-fPIC",
                    "-I" + str(ROOT / "tests/render"),
                    "-I" + str(ROOT),
                    str(ROOT / "tests/render/hud_compositor.c"),
                    "-lm",
                    "-o",
                    str(hud_library),
                ],
                check=True,
            )
            hud_native = C.CDLL(str(hud_library))
            hud_native.ki_host_hud_init.argtypes = [C.c_void_p, C.c_int]
            hud_native.ki_host_hud_draw.argtypes = [C.c_void_p, C.c_void_p]
            hud_blob = (ROOT / "assets/generated/hud.bin").read_bytes()
            hud_data = C.create_string_buffer(hud_blob)
            hud_native.ki_host_hud_init(hud_data, len(hud_blob))
            report["hud_asset_sha256"] = hashlib.sha256(hud_blob).hexdigest()
            report["capture_phase"] = "after actor/effect and HUD passes; neutral movement lab only"
            report["limitations"].append(
                "HUD is source-qualified production host C, not an independent Python HUD implementation; current capture mode requires full health, zero scores, no transients/tint/flash and lab timer98."
            )
        total = 0
        cases = captured_scenarios(args.native_log) if args.native_log else scenarios(groups)
        for case in cases:
            original = stage.fractional(case["scroll"]).copy()
            pixels = rgba5551(original)
            parameters = np.array(
                [a + [1 if p == 1 and a[4] == 1 else 0, 0] for p, a in enumerate(case["actors"])],
                dtype=np.int32,
            )
            # Native interface receives float32 anchors. Do not inject Q16
            # values that float32 cannot represent then compare different inputs.
            for actor in case["actors"]:
                assert all(int(np.float32(actor[k] / 65536) * 65536) == actor[k] for k in [1, 2])
            native.ki_host_compositor_draw(pixels.ctypes.data, parameters.ctypes.data)
            for player, actor in enumerate(case["actors"]):
                address = groups[player, actor[4]][actor[5] - 1]
                shadow_oracle(
                    original,
                    ram,
                    address,
                    actor,
                    original_shadow_limit(ram, player, actor[4], actor[5]),
                )
            glow_oracle(original, ram, case["actors"][1])
            for player in [1, 0]:
                actor = case["actors"][player]
                address = groups[player, actor[4]][actor[5] - 1]
                sprite_oracle(original, decoded[player, address], actor)
            expected = rgba5551(original)
            if hud_native:
                # Fail closed if this ceases to be the declared movement-only
                # fixture; never hide combat/effects under a guessed HUD.
                row = case["captured_telemetry"]
                assert row and row["tick"] == case["tick"], case["name"]
                assert (row["stage"], row["character1"], row["character2"]) == (stage_id, 0, 1), (
                    case["name"],
                    row,
                )
                assert row["render_scroll"] == case["scroll"], case["name"]
                for player, actor in enumerate(case["actors"], 1):
                    assert (row["g" + str(player)], row["f" + str(player)]) == tuple(actor[4:]), (
                        case["name"]
                    )
                for key in ("life1", "life2"):
                    assert row[key] == 0x7800, (case["name"], key, row[key])
                for key in ("bar1", "bar2", "score1", "score2", "effects_active", "hits1", "hits2"):
                    assert row[key] == 0, (case["name"], key, row[key])
                parameters = np.array(
                    [0x7800, 0x7800, 0, 0, 0, 0, 0] * 2 + [221 + case["tick"], 98, 42],
                    dtype=np.uint32,
                )
                for buffer in (pixels, expected):
                    hud_native.ki_host_hud_draw(buffer.ctypes.data, parameters.ctypes.data)
            bad_y, bad_x = np.where(pixels != expected)
            case["mismatches"] = len(bad_x)
            case["rgba5551_sha256"] = hashlib.sha256(pixels.astype(">u2").tobytes()).hexdigest()
            if "captured_fnv" in case:
                case["oracle_fnv"] = fnv1a(expected.astype(">u2").tobytes())
            report["cases"].append(case)
            total += pixels.size
            if len(bad_x):
                case["first_mismatches"] = [
                    [int(x), int(y), int(pixels[y, x]), int(expected[y, x])]
                    for y, x in zip(bad_y[:20], bad_x[:20])
                ]
                args.report.write_text(json.dumps(report, indent=2) + "\n")
                raise AssertionError(
                    f"{case['name']}: {len(bad_x)} differing pixels; see {args.report}"
                )
            if "captured_fnv" in case and case["captured_fnv"] != case["oracle_fnv"]:
                args.report.write_text(json.dumps(report, indent=2) + "\n")
                raise AssertionError(
                    f"{case['name']}: N64 framebuffer FNV {case['captured_fnv']:08x} != independent oracle {case['oracle_fnv']:08x}"
                )
    if not total:
        raise ValueError("No framebuffer cases were compared")
    report.update(
        passed=True, cases_checked=len(report["cases"]), pixels_compared=total, pixel_mismatches=0
    )
    if args.native_log:
        report["native_log"] = str(args.native_log.resolve())
        report["native_log_sha256"] = hashlib.sha256(args.native_log.read_bytes()).hexdigest()
        report["validation"] = (
            "Captured N64 emulator framebuffer FNV versus independent original-RAM Python oracle; actual native C host compositor also matches"
        )
        report["limitations"][0] = (
            "Emulator framebuffer hash check plus host pixel comparison; physical N64 hardware is untested."
        )
    if args.rom:
        report["rom_path"] = str(args.rom.resolve())
        report["rom_sha256"] = hashlib.sha256(args.rom.read_bytes()).hexdigest()
    args.report.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            {
                key: report[key]
                for key in ["passed", "cases_checked", "pixels_compared", "pixel_mismatches"]
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
