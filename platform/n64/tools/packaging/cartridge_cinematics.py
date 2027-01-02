"""Prepare the cartridge cinematic tables and preserve the direct-read combat prefixes."""

from collections import Counter, defaultdict
from pathlib import Path
import re
import struct

from fighter_pages import pose_reads


BANKS = ("fighter-stream.bin", "fighter-effects.bin")
# Streams reached by No Mercy and Ultimate scripts, including opponent reactions.
# Each row follows the native fighter order (TJ Combo through Spinal).
NO_MERCY_BODY_STREAMS = (
    (1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 13, 18, 19, 20),
    (1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 15, 18, 19, 20),
    (1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 18, 19, 20),
    (1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 18, 19, 20),
    (1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 18, 19, 20),
    (1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 18, 19, 20),
    (1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15, 18, 19, 20),
    (1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 18, 19, 20),
    (1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 18, 19, 20),
    (1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 18, 19, 20),
)
NO_MERCY_GLOW_STREAMS = (
    (3, 5, 6, 19),
    (1, 2, 3, 5, 6, 15, 19, 20),
    (3, 5, 6, 11, 19),
    (1, 3, 5, 6, 11, 19),
    (1, 3, 5, 6, 8, 19),
    (1, 3, 5, 6, 8, 11, 19),
    (3, 5, 6, 11, 18, 19),
    (1, 2, 3, 4, 5, 6, 8, 10, 11, 12, 13, 18, 19, 20),
    (3, 5, 6, 8, 19),
    (1, 3, 5, 6, 19),
)
VICTORY_STREAM = 0
# ki_combat_begin_timeout loads stream 9 for the loser or both fighters on a draw.
TIMEOUT_STREAM = 9
# All ten Humiliation scripts request the winner's stream 16 and the
# opponent's stream 17. Cinder also has glow poses for both.
HUMILIATION_STREAMS = (16, 17)
NATIVE_TABLE = (
    Path(__file__).resolve().parents[4] / "core/generated/fighter_stream_native_cinematics.h"
)
BANK_LENGTH = dict(zip(BANKS, ("KI_BODY_STREAM_BYTES", "KI_EFFECT_STREAM_BYTES")))


def half_detail(pose):
    """Share one palette sample per 2×2 cell, preserving coverage and anchors."""
    _, _, width, height = struct.unpack_from("<4h", pose)
    cells = defaultdict(list)
    cursor = 8
    for y in range(height):
        end = cursor + pose[cursor]
        cursor += 1
        x = 0
        while cursor < end:
            _, skip, count = pose[cursor : cursor + 3]
            cursor += 3
            x += skip
            assert count > 0 and cursor + count <= end and x + count <= width + 1
            for i in range(count):
                cells[(x + i) // 2, y // 2].append(cursor + i)
            x += count
            cursor += count
        assert cursor == end
    out = bytearray(pose)
    for offsets in cells.values():
        color = Counter(pose[i] for i in offsets).most_common(1)[0][0]
        for i in offsets:
            out[i] = color
    return out


def resample_group(group, count, body):
    end = len(group)
    assert group[2] == count and struct.unpack_from("<I", group, 4)[0] == end
    table_end = 8 + 4 * count
    offsets = struct.unpack_from(f"<{count}I", group, 8)
    points = sorted(set(offsets) - {end})
    assert points and offsets[0] != end and table_end <= points[0] <= points[-1] <= end - 8
    limits = dict(zip(points, points[1:] + [end]))
    # Existing empty slots inherit the previous pose. Keep the first, every
    # other following pose, and the final pose. The script still sees all slots.
    slots = []
    for point in offsets:
        slots.append(point if point != end else slots[-1])
    held = [slots[i if i == count - 1 else i // 2 * 2] for i in range(count)]
    out = bytearray(group[:table_end])
    moved = {}
    for point in sorted(set(held)):
        moved[point] = len(out)
        pose = group[point : limits[point]]
        out.extend(half_detail(pose) if body else pose)
    struct.pack_into("<I", out, 4, len(out))
    struct.pack_into(f"<{count}I", out, 8, *(moved[point] for point in held))
    return out


def timeout_body(group, count):
    """Pair colors inside each opaque run, preserving row edges and the entire pose table."""
    out = bytearray(group)
    _, poses = pose_reads(group, (0, len(group), count))
    for start, size in set(poses):
        height = struct.unpack_from("<H", group, start + 6)[0]
        pos = start + 8
        for _ in range(height):
            end = pos + group[pos]
            assert pos < end <= start + size
            pos += 1
            while pos < end:
                assert pos + 3 <= end
                width = group[pos + 2]
                pos += 3
                assert pos + width <= end
                # An odd final pixel retains its own color.
                out[pos + 1 : pos + width : 2] = group[pos : pos + width - 1 : 2]
                pos += width
    return out


def repack_bank(raw, groups, name, prefix):
    """Keep the direct prefix and relocate unique cinematic groups after it."""
    body = name == BANKS[0]
    descriptors = {}
    references = defaultdict(list)
    exact_groups = set()
    no_mercy = NO_MERCY_BODY_STREAMS if body else NO_MERCY_GLOW_STREAMS
    for fighter_id, streams in enumerate(no_mercy):
        for stream in streams:
            entry = groups["cinematics"][fighter_id][stream]
            group = entry if body else entry["glow"]
            assert group["bytes"] and group["frames"], (
                f"Missing No Mercy group {name} {fighter_id}:{stream}"
            )
            exact_groups.add((group["offset"], group["bytes"]))
    for fighter_id, fighter in enumerate(groups["cinematics"]):
        for stream, entry in enumerate(fighter):
            group = entry if body else entry.get("glow", {})
            if group.get("bytes"):
                key = group["offset"], group["bytes"]
                references[key].append((fighter_id, stream))
                count = group["frames"]
                assert descriptors.setdefault(key, count) == count
                if stream in (VICTORY_STREAM, TIMEOUT_STREAM) or stream in HUMILIATION_STREAMS:
                    exact_groups.add(key)
    out = bytearray(raw[:prefix])
    relocations = {}
    shared_timeouts = []
    cursor = prefix
    for (start, size), count in sorted(descriptors.items()):
        assert prefix <= cursor <= start and start + size <= len(raw)
        out.extend(raw[cursor:start])
        out.extend(bytes(-len(out) % 8))
        group = raw[start : start + size]
        refs = references[start, size]
        timeouts = [ref for ref in refs if body and ref[1] == TIMEOUT_STREAM]
        if timeouts and len(timeouts) == len(refs):
            group = timeout_body(group, count)
        elif timeouts:
            # Orchid shares a timeout with a finisher. Append the reduced copy
            # after all ordinary groups to keep their page boundaries stable.
            shared_timeouts.append((timeouts, timeout_body(group, count)))
        elif (start, size) not in exact_groups:
            group = resample_group(group, count, body)
        for ref in refs:
            relocations[ref] = len(out), len(group)
        out.extend(group)
        cursor = start + size
    out.extend(raw[cursor:])
    for refs, group in shared_timeouts:
        out.extend(bytes(-len(out) % 8))
        for ref in refs:
            relocations[ref] = len(out), len(group)
        out.extend(group)
    struct.pack_into(">I", out, 12, len(out))
    assert out[16:prefix] == raw[16:prefix]
    for key in exact_groups:
        for ref in references[key]:
            if body and ref[1] == TIMEOUT_STREAM:
                continue
            start, size = key
            offset, extent = relocations[ref]
            assert extent == size and out[offset : offset + size] == raw[start : start + size]
    return bytes(out), relocations


def cartridge_cinematics_table(banks):
    text = NATIVE_TABLE.read_text()
    pattern = re.compile(r"^(\s*\{\d+,\d+,\d+,\{)([\d,]+)(\},\{)([\d,]+)(\}\},)$", re.M)

    entries = iter((fighter, stream) for fighter in range(11) for stream in range(25))

    def descriptor(fields, bank, ref):
        offset, size, *rest = (int(value) for value in fields.split(","))
        if size:
            offset, size = banks[bank][1][ref]
        return ",".join(str(value) for value in (offset, size, *rest))

    def replace(match):
        start, body, middle, glow, end = match.groups()
        ref = next(entries)
        return (
            start + descriptor(body, BANKS[0], ref) + middle + descriptor(glow, BANKS[1], ref) + end
        )

    text, count = pattern.subn(replace, text)
    assert count == 11 * 25, "Unexpected native cinematic table"
    for bank, (length, _) in banks.items():
        text, count = re.subn(rf"(?<=#define {BANK_LENGTH[bank]} )\d+", str(length), text)
        assert count == 1
    declaration = "const KiCinematic ki_cinematics[KI_FIGHTER_ASSET_CHARACTERS][25]"
    prefix, table = text.split(f"static {declaration} = ", 1)
    initializer, defines = table.split(";\n", 1)
    text = (
        f"{prefix}extern {declaration};\n"
        f"#ifdef KI_N64_DEFINE_CARTRIDGE_CINEMATICS\n"
        f"{declaration} = {initializer};\n"
        f"#endif\n{defines}"
    )
    return text


def compact_groups(characters):
    """Store a fighter's distinct records once, with a byte index per script ID."""
    rows, bases, indices = [], [], []
    if len(characters) != 11 or any(len(groups) != 200 for groups in characters):
        raise ValueError("Expected 200 ordinary groups for each of 11 fighters")
    for groups in characters:
        bases.append(len(rows))
        local, ids = {}, []
        for group in groups:
            row = (
                group["offset"],
                group["bytes"],
                group["frames"],
                group["actual_group"],
                group.get("body_rle", 0),
                group.get("additive_rle", 0),
            )
            if row not in local:
                local[row] = len(local)
                rows.append(row)
            ids.append(local[row])
        indices.append(ids)
    return rows, bases, indices


def cartridge_group_tables(groups):
    lines = ["#ifdef KI_N64_DEFINE_CARTRIDGE_CINEMATICS"]
    for name, key in (("body", "groups"), ("glow", "character_effects")):
        rows, bases, indices = compact_groups(groups[key])
        lines.append(f"static const KiFighterGroup {name}_rows[] = {{")
        lines.extend("{" + ",".join(map(str, row)) + "}," for row in rows)
        lines.append("};")
        lines.append(f"static const uint16_t {name}_base[] = {{" + ",".join(map(str, bases)) + "};")
        lines.append(f"static const uint8_t {name}_index[KI_FIGHTER_ASSET_CHARACTERS][200] = {{")
        lines.extend("{" + ",".join(map(str, row)) + "}," for row in indices)
        lines.append("};")
    return "\n".join(lines + ["#endif", ""])
