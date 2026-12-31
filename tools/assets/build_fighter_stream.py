#!/usr/bin/env python3
"""Preserve original compressed fighter groups; separate character from player.
Unsupported non-body groups remain inventoried, never reinterpreted as body RLE.
"""

import argparse, hashlib, json, struct
from pathlib import Path
from decode_fighters import LAB, ROOT, decode, BASE
from inventory_character import sprite_groups

import arcade_ram

CHARACTERS = (2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11)
PALETTES = (
    7,
    32,
    44,
    1,
    49,
    19,
    25,
    37,
    55,
    13,
    61,
)  # Original first palettes; Eyedol026fc/natural actor+8C.
VERSION = 3
# Original 0d960/0d8f0 streams required by TJ76/80/81 against Sabrewulf,
# plus all three ordinary winner streams and Sabre71/82/83 against TJ.
# Existing streams retain their packed order; append source-selected additions
# afterward so every previous payload offset remains valid.
CINEMATICS = {
    2: (0, 1, 2, 8, 13, 15, 16, 17),
    6: (0, 13),
    8: (0, 1, 10, 11, 13, 16, 17),
    1: (0, 13),
    9: (0, 13),
    4: (0, 13),
    5: (0, 13),
    7: (0, 13),
    10: (0, 13),
    3: (0, 13),
    11: (0,),
}

# Spinal Ultimate94 (ordinary fatality shared script): self67(1), victim68(4).
CINEMATIC_ADDITIONS = {3: (1,), 7: (4,)}
# Orchid action 97 loads streams 1 and 8 and the opponent's streams 6 and 7.
# The recovered opponent for the Castle failure was Sabrewulf.
ORCHID_FINISH = {9: (1, 8), 8: (6, 7)}
# BFBC/06FE8 use original stream 9 for alternate result poses.
TIMEOUT_CINEMATICS = {character: (9,) for character in CHARACTERS}


def additive_frame_size(source, address):
    """Strict source107a8/1180c row validation; never treat these bytes as body RLE."""
    p = address - BASE
    _, _, width, height = struct.unpack_from("<hhhh", source, p)
    p += 8
    assert width >= 0 and height >= 0
    for row in range(height):
        end = p + source[p]
        p += 1
        x = 0
        while p < end:
            x += source[p]
            p += 1
            while p < end:
                code = source[p]
                p += 1
                if not code:
                    break
                x += (code & 7) + 1
                assert x <= width, (hex(address), row, x, width)
        assert p == end
    return p - (address - BASE)


def validate_cinematic_group(bundle, start, source_address, frame_size):
    group, _, frames, _, size = struct.unpack_from("<BBBBI", bundle, start)
    assert group < 200 and frames and 8 + frames * 4 <= size <= len(bundle) - start
    offsets = struct.unpack_from(f"<{frames}I", bundle, start + 8)
    assert offsets[0] != size
    for offset in sorted(set(offsets) - {size}):
        assert 8 + frames * 4 <= offset <= size - 8
        assert offset + frame_size(source_address + start + offset) <= size
    return group, frames, size


def cinematic_payload_offsets(cinematics, bank, additive=False):
    offsets = {}
    for entries in cinematics:
        for entry in entries:
            group = entry.get("glow", {}) if additive else entry
            size = group.get("bytes", 0)
            if size:
                offset = group["offset"]
                offsets.setdefault(bytes(bank[offset : offset + size]), offset)
    return offsets


def write_banks(directory, blob, effects):
    directory.mkdir(parents=True, exist_ok=True)
    for name, magic, bank in (
        ("fighter-stream.bin", b"KIFB", blob),
        ("fighter-effects.bin", b"KIFE", effects),
    ):
        bank[:16] = struct.pack(">4sIII", magic, VERSION, len(CHARACTERS), len(bank))
        (directory / name).write_bytes(bank)


def cinematic_declarations(cinematics, maxgroup, maxruns, maxcolors, blob, effects):
    h = ["static const KiCinematic ki_cinematics[KI_FIGHTER_ASSET_CHARACTERS][25] = {"]
    for entries in cinematics:
        h.append("{")
        for g in entries:
            glow = g.get("glow", {})
            h.append(
                " {%d,%d,%d,{%d,%d,%d,%d,%d,0},{%d,%d,%d,%d,0,%d}},"
                % (
                    g["sector"],
                    g["sectors"],
                    g["group"],
                    g["offset"],
                    g["bytes"],
                    g["frames"],
                    g["group"],
                    g["body_rle"],
                    glow.get("offset", 0),
                    glow.get("bytes", 0),
                    glow.get("frames", 0),
                    glow.get("actual_group", 0),
                    int(bool(glow)),
                )
            )
        h.append("},")
    h.append("};")
    h += [
        f"#define KI_BODY_GROUP_CAPACITY {((maxgroup + 15) // 16) * 16}",
        f"#define KI_BODY_RUN_CAPACITY {maxruns}",
        f"#define KI_BODY_COLOR_CAPACITY {maxcolors}",
        f"#define KI_BODY_STREAM_BYTES {len(blob)}",
        f"#define KI_EFFECT_STREAM_BYTES {len(effects)}",
    ]
    return h


def build(ram_path, disk_path, manifest_path=None):
    if manifest_path is None:
        manifest_path = ROOT / "build" / "verification" / "fighter-stream-manifest.json"
        manifest_path.parent.mkdir(parents=True, exist_ok=True)
    ram = ram_path.read_bytes()
    blob = bytearray(16)
    effects = bytearray(16)
    groups = []
    fxgroups = []
    sizes = []
    failures = []
    cinematics = []

    def append(out, data):
        while len(out) % 8:
            out.append(0)
        off = len(out)
        out.extend(data)
        return off

    def append_unique(out, data, offsets):
        if data not in offsets:
            offsets[data] = append(out, data)
        return offsets[data]

    for pal in PALETTES:
        append(blob, struct.pack(">128H", *struct.unpack_from("<128H", ram, 0x90100 + pal * 256)))
    for addr in struct.unpack_from("<14I", ram, 0x34714):
        append(effects, struct.pack(">32H", *struct.unpack_from("<32H", ram, addr - BASE)))
    maxruns = maxcolors = maxframe = maxgroup = 0
    decoded_counts = []
    with disk_path.open("rb") as disk:
        for character, char in enumerate(CHARACTERS):
            if struct.unpack_from("<I", ram, 0x88D84 + char * 4)[0]:
                source = ram
                table = struct.unpack_from("<I", ram, 0x88D84 + char * 4)[0] - BASE
                lookup = struct.unpack_from("<200I", ram, table)
                fxoff = struct.unpack_from("<I", ram, 0xD86C + (char - 1) * 12 + 8)[0]
                fxlookup = struct.unpack_from("<200I", ram, table + 800) if fxoff else None
            else:
                sector, count, fxoff = struct.unpack_from("<III", ram, 0xD86C + (char - 1) * 12)
                disk.seek(sector * 512)
                bundle = disk.read(count * 512)
                assert len(bundle) == count * 512
                body, _ = sprite_groups(bundle, 0)
                fx, _ = sprite_groups(bundle, fxoff)
                # Reproduce 106d4–10794 for an unloaded character: default every lookup to bank's first group,
                # then overwrite each explicitly numbered group. A private synthetic RAM
                # view lets the established decoder validate disk bytes with the real palette.
                source = bytearray(ram)
                base = len(ram)
                source[base : base + len(bundle)] = bundle
                lookup = [BASE + base] * 200
                fxlookup = [BASE + base + fxoff] * 200
                for g in body:
                    lookup[g["group"]] = BASE + base + g["offset"]
                for g in fx:
                    fxlookup[g["group"]] = BASE + base + g["offset"]
            seen = {}
            entries = []
            decoded_count = 0
            for addr in lookup:
                if addr not in seen:
                    p = addr - BASE
                    count = source[p + 2]
                    size = struct.unpack_from("<I", source, p + 4)[0]
                    actual = source[p]
                    off = append(blob, source[p : p + size])
                    valid = True
                    for frameoff in sorted(
                        set(struct.unpack_from("<" + str(count) + "I", source, p + 8)) - {size}
                    ):
                        try:
                            f = decode(source, addr + frameoff, PALETTES[character])
                            assert frameoff + f["raw_bytes"] <= size
                            maxruns = max(maxruns, len(f["runs"]))
                            maxcolors = max(maxcolors, sum(r[3] for r in f["runs"]))
                            maxframe = max(maxframe, f["raw_bytes"])
                            decoded_count += 1
                        except (AssertionError, IndexError) as e:
                            valid = False
                            failures.append(
                                {
                                    "character": character,
                                    "group": actual,
                                    "frame_address": hex(addr + frameoff),
                                    "reason": str(e),
                                }
                            )
                    additive = False
                    if not valid:
                        try:
                            for frameoff in sorted(
                                set(struct.unpack_from("<" + str(count) + "I", source, p + 8))
                                - {size}
                            ):
                                assert (
                                    frameoff + additive_frame_size(source, addr + frameoff) <= size
                                )
                            additive = True
                        except (AssertionError, IndexError, struct.error):
                            pass
                    seen[addr] = {
                        "offset": off,
                        "bytes": size,
                        "frames": count,
                        "actual_group": actual,
                        "body_rle": int(valid),
                        "additive_rle": int(additive),
                        "address": addr,
                    }
                    maxgroup = max(maxgroup, size)
                entries.append(seen[addr])
            groups.append(entries)
            sizes.append(sum(x["bytes"] for x in seen.values()))
            decoded_counts.append(decoded_count)
            seen = {}
            entries = []
            for addr in fxlookup or [0] * 200:
                if not addr:
                    entries.append(
                        {"offset": 0, "bytes": 0, "frames": 0, "actual_group": 0, "address": 0}
                    )
                    continue
                if addr not in seen:
                    p = addr - BASE
                    count = source[p + 2]
                    size = struct.unpack_from("<I", source, p + 4)[0]
                    off = append(effects, source[p : p + size])
                    seen[addr] = {
                        "offset": off,
                        "bytes": size,
                        "frames": count,
                        "actual_group": source[p],
                        "address": addr,
                    }
                entries.append(seen[addr])
            fxgroups.append(entries)
        for character, char in enumerate(CHARACTERS):
            entries = []
            for index in range(25):
                table = struct.unpack_from("<I", ram, 0xD960 + index * 8)[0] - BASE
                sector, count = struct.unpack_from("<IH", ram, table + char * 8 - 8)
                entry = {
                    "sector": sector,
                    "sectors": count,
                    "group": 0,
                    "offset": 0,
                    "bytes": 0,
                    "frames": 0,
                    "body_rle": 0,
                }
                entries.append(entry)
            cinematics.append(entries)
        for selected in (CINEMATICS, CINEMATIC_ADDITIONS, ORCHID_FINISH, TIMEOUT_CINEMATICS):
            for character, char in enumerate(CHARACTERS):
                for index in sorted(selected.get(char, ())):
                    entry = cinematics[character][index]
                    sector, count = entry["sector"], entry["sectors"]
                    disk.seek(sector * 512)
                    bundle = disk.read(count * 512)
                    assert len(bundle) == count * 512
                    group, reserved, n, reserved2, size = struct.unpack_from("<BBBBI", bundle)
                    assert 0 < n and 8 + n * 4 <= size <= len(bundle)
                    source = ram + bundle
                    address = BASE + len(ram)
                    for frameoff in sorted(
                        set(struct.unpack_from("<" + str(n) + "I", bundle, 8)) - {size}
                    ):
                        f = decode(source, address + frameoff, PALETTES[character])
                        assert frameoff + f["raw_bytes"] <= size
                        maxruns = max(maxruns, len(f["runs"]))
                        maxcolors = max(maxcolors, sum(r[3] for r in f["runs"]))
                        maxframe = max(maxframe, f["raw_bytes"])
                    entry.update(
                        group=group,
                        offset=append(blob, bundle[:size]),
                        bytes=size,
                        frames=n,
                        body_rle=1,
                        sha256=hashlib.sha256(bundle[:size]).hexdigest(),
                    )
                    maxgroup = max(maxgroup, size)
    # Original 0d8f0 installs a second, additive group for these streams.
    # Keep Riptor's existing effect offset and append the new groups after it.
    with disk_path.open("rb") as disk:
        for char, index, expected_group, expected_frames in (
            (10, 0, 165, 43),
            (9, 1, 105, 37),
            (8, 6, 160, 15),
            (9, 8, 106, 25),
        ):
            entry = cinematics[CHARACTERS.index(char)][index]
            disk.seek(entry["sector"] * 512)
            bundle = disk.read(entry["sectors"] * 512)
            p = entry["bytes"]
            group, reserved, n, reserved2, size = struct.unpack_from("<BBBBI", bundle, p)
            assert (
                group == entry["group"] == expected_group
                and n == entry["frames"] == expected_frames
            )
            assert 8 + n * 4 <= size and p + size <= len(bundle)
            source = ram + bundle
            address = BASE + len(ram) + p
            for frameoff in sorted(
                set(struct.unpack_from("<" + str(n) + "I", bundle, p + 8)) - {size}
            ):
                assert frameoff + additive_frame_size(source, address + frameoff) <= size
            entry["glow"] = {
                "offset": append(effects, bundle[p : p + size]),
                "bytes": size,
                "frames": n,
                "actual_group": group,
                "sha256": hashlib.sha256(bundle[p : p + size]).hexdigest(),
            }
    # Keep compact ROMFS bytes and buffer capacities stable for the N64.
    compact = cinematic_declarations(cinematics, maxgroup, maxruns, maxcolors, blob, effects)
    write_banks(ROOT / "assets/generated", blob, effects)
    out = ROOT / "build/fighter-stream-evidence"
    # 0279c..027bc installs the first group by its body ID and attaches the
    # following block to that ID's additive lookup. Validate both formats before
    # admitting additional streams. Keep invalid and empty originals explicit.
    unsupported_cinematics = []
    body_offsets = cinematic_payload_offsets(cinematics, blob)
    glow_offsets = cinematic_payload_offsets(cinematics, effects, additive=True)
    with disk_path.open("rb") as disk:
        for character, char in enumerate(CHARACTERS):
            for index, entry in enumerate(cinematics[character]):
                sector, count = entry["sector"], entry["sectors"]
                if not count:
                    unsupported_cinematics.append(
                        {"character": char, "index": index, "reason": "empty sector span"}
                    )
                    continue
                disk.seek(sector * 512)
                bundle = disk.read(count * 512)
                assert len(bundle) == count * 512
                source = ram + bundle
                address = BASE + len(ram)
                if not entry["bytes"]:
                    frames_decoded = []

                    def body_size(frame_address):
                        frame = decode(source, frame_address, PALETTES[character])
                        size = frame["raw_bytes"]
                        frames_decoded.append(
                            (len(frame["runs"]), sum(run[3] for run in frame["runs"]), size)
                        )
                        return size

                    try:
                        group, n, size = validate_cinematic_group(bundle, 0, address, body_size)
                    except (AssertionError, IndexError, struct.error):
                        unsupported_cinematics.append(
                            {
                                "character": char,
                                "index": index,
                                "reason": "body decode or group bounds",
                            }
                        )
                        continue
                    payload = bundle[:size]
                    entry.update(
                        group=group,
                        offset=append_unique(blob, payload, body_offsets),
                        bytes=size,
                        frames=n,
                        body_rle=1,
                        sha256=hashlib.sha256(payload).hexdigest(),
                    )
                    maxgroup = max(maxgroup, size)
                    for runs, colors, frame_size in frames_decoded:
                        maxruns = max(maxruns, runs)
                        maxcolors = max(maxcolors, colors)
                        maxframe = max(maxframe, frame_size)
                if not entry.get("glow"):
                    start = entry["bytes"]
                    try:
                        group, n, size = validate_cinematic_group(
                            bundle, start, address, lambda frame: additive_frame_size(source, frame)
                        )
                        assert (group, n) == (entry["group"], entry["frames"])
                    except (AssertionError, IndexError, struct.error):
                        continue
                    payload = bundle[start : start + size]
                    entry["glow"] = {
                        "offset": append_unique(effects, payload, glow_offsets),
                        "bytes": size,
                        "frames": n,
                        "actual_group": group,
                        "sha256": hashlib.sha256(payload).hexdigest(),
                    }
    write_banks(out, blob, effects)
    native = cinematic_declarations(cinematics, maxgroup, maxruns, maxcolors, blob, effects)
    for path, table in (
        ("core/generated/fighter_stream_native_cinematics.h", native),
        ("platform/n64/src/policy/common/core/generated/fighter_cinematics.h", compact),
    ):
        # A fresh clone has no policy/common/core/generated folder.
        (ROOT / path).parent.mkdir(parents=True, exist_ok=True)
        (ROOT / path).write_text(
            "/* Generated by tools/assets/build_fighter_stream.py from original private RAM/disk. */\n"
            + "\n".join(table)
            + "\n"
        )
    h = [
        "/* Generated by tools/assets/build_fighter_stream.py from original private RAM/disk. */",
        "#ifndef KI_FIGHTER_STREAM_DATA_H",
        "#define KI_FIGHTER_STREAM_DATA_H",
        "#include <stdint.h>",
        f"#define KI_FIGHTER_ASSET_VERSION {VERSION}",
        f"#define KI_FIGHTER_ASSET_CHARACTERS {len(CHARACTERS)}",
        # The N64 retains both 11 x 200 tables. Keep each record at 16 bytes
        # so the actor scripts and the combo bank fit together at boot.
        "typedef struct { uint32_t offset,bytes; uint16_t frames,actual_group,body_rle,additive_rle; } KiFighterGroup;",
    ]
    for name, all_entries in [
        ("ki_fighter_groups", groups),
        ("ki_fighter_character_effect_groups", fxgroups),
    ]:
        h.append(f"static const KiFighterGroup {name}[KI_FIGHTER_ASSET_CHARACTERS][200] = {{")
        for entries in all_entries:
            h.append("{")
            for g in entries:
                assert g.get("body_rle", 0) in (0, 1) and g.get("additive_rle", 0) in (0, 1)
                h.append(
                    " {%d,%d,%d,%d,%d,%d},"
                    % (
                        g["offset"],
                        g["bytes"],
                        g["frames"],
                        g["actual_group"],
                        g.get("body_rle", 0),
                        g.get("additive_rle", 0),
                    )
                )
            h.append("},")
        h.append("};")
    h.append(
        "typedef struct { uint32_t sector; uint16_t sectors,group; KiFighterGroup body,glow; } KiCinematic;"
    )
    h += [
        "#define ki_fighter_effect_groups ki_fighter_character_effect_groups[1]",
        '#include "core/generated/fighter_cinematics.h"',
        "#endif",
    ]
    (ROOT / "core/generated/fighter_stream_data.h").write_text("\n".join(h) + "\n")
    report = {
        "format_version": VERSION,
        "characters": list(CHARACTERS),
        "palettes": list(PALETTES),
        "body_bytes": len(blob),
        "effect_bytes": len(effects),
        "character_group_bytes": sizes,
        "decoded_unique_body_frames": decoded_counts,
        "max_group_bytes": maxgroup,
        "max_body_runs": maxruns,
        "max_opaque_pixels": maxcolors,
        "max_frame_raw_bytes": maxframe,
        "body_sha256": hashlib.sha256(blob).hexdigest(),
        "effects_sha256": hashlib.sha256(effects).hexdigest(),
        "non_body_format_frames": failures,
        "source_ram": str(ram_path),
        "source_disk": str(disk_path),
    }
    report["additive_body_groups"] = [
        {"character": ch, "group": g["actual_group"], "address": hex(g["address"])}
        for ch, entries in enumerate(groups)
        for i, g in enumerate(entries)
        if i == g["actual_group"] and g.get("additive_rle")
    ]
    report["cinematics"] = cinematics
    report["unsupported_cinematics"] = unsupported_cinematics
    manifest_path.write_text(json.dumps(report, indent=2) + "\n")
    (out / "groups.json").write_text(
        json.dumps(
            {"groups": groups, "character_effects": fxgroups, "cinematics": cinematics}, indent=2
        )
        + "\n"
    )
    print(
        json.dumps(
            {k: v for k, v in report.items() if k not in ("non_body_format_frames", "cinematics")},
            indent=2,
        )
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", type=Path, default=arcade_ram.MAIN, help="Main RAM snapshot")
    parser.add_argument("--disk", type=Path, default=LAB.parent / "kinst.raw")
    parser.add_argument("--manifest", type=Path)
    args = parser.parse_args()
    build(args.ram, args.disk, args.manifest)
