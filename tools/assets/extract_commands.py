#!/usr/bin/env python3
"""Extract ordered Combo/Fulgore/Sabrewulf/Jago commands from private arcade RAM."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct

import arcade_ram

ROOT = Path(__file__).resolve().parents[2]
BASE = 0x88000000
CHARACTERS = (2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11)
STANCES = (0, 2, 3)
GATE_COUNTS = (20, 23, 18, 22, 20, 19, 16, 17, 19, 20, 15)
PROGRAM_COUNTS = (100, 102, 104, 102, 102, 94, 91, 126, 116, 131, 50)
# Source-exact union of each accepted typed table and its terminated lists.
# Segment hashes pin immutable v1.5d bytes independently of mutable RAM state.
PERMISSION_SPANS = {
    1: (0x88047228, 0x88047306, "e8412d7255cccab086599475d78897d668c174298fd04bc1b869e24ecd2ea108"),
    2: (0x8804C7CC, 0x8804C88A, "58e8297e6da6294d0e59a47363e8076e67a3a8a2fe0bb51157c467b1d5406b3c"),
    3: (0x88052B90, 0x88052CFC, "e3cf601187e66141137befc498a117f4f9810c7e9e5e7e62feb9cb2c73e29f6e"),
    4: (0x880584D0, 0x8805857F, "5809d9031efcd24d9023250cbed5280041bad0a6f4b38ebedf00ded946c2c89f"),
    5: (0x8805E110, 0x8805E198, "4e7c181c882ffe01d81cbb58462aa5199439cddda8ecbcc1963711271764c5a3"),
    6: (0x88064F8C, 0x880650D6, "026ce97316a81177be21c82dddbd4b8f812582cb8c686c87c513997875e10a68"),
    7: (0x8806B050, 0x8806B0DA, "ccc5b4a3cf785e4ad09df7bf44134a4abfcdeb1f420329c1e2748dc62a3c5188"),
    8: (0x88070804, 0x8807089A, "c2bfc9036cd0d34e86e50b10ed19992e7c792572ab17fa67027ad7bffa616923"),
    9: (0x8807C17C, 0x8807C21F, "9adc53da6d9801b133e1eb3d10612e23f6eaba0f62a02fd903d09759becc7164"),
    10: (
        0x8807628C,
        0x88076363,
        "48c138a6921114eaa017807814b85ac66d824eed296f3d43e91e9b051b9592ec",
    ),
    11: (
        0x8807E588,
        0x8807E5E9,
        "a047d11fc5bc640e1846018e4cd41f68b5869a2ac42a77cb1cced69826a458a6",
    ),
}


def merged_intervals(intervals):
    merged = []
    for start, end in sorted(intervals):
        if merged and start <= merged[-1][1]:
            merged[-1][1] = max(merged[-1][1], end)
        else:
            merged.append([start, end])
    return merged


class Image:
    def __init__(self, data):
        self.data = data

    def read(self, address, size):
        offset = address - BASE
        if offset < 0 or size < 0 or offset + size > len(self.data):
            raise ValueError(f"Out-of-image read: {address:#x}, {size} bytes")
        return self.data[offset : offset + size]

    def u32(self, address):
        if address & 3:
            raise ValueError(f"Unaligned pointer table: {address:#x}")
        return struct.unpack("<I", self.read(address, 4))[0]

    def pointer(self, address):
        target = self.u32(address)
        self.read(target, 1)
        return target


def program(image, address):
    data = bytearray()
    for offset in range(0, 768, 3):
        triple = image.read(address + offset, 3)
        token, first, last = triple
        data.extend(triple)
        if token == 0xFF:
            # Zero is a valid action descriptor, not a command-list sentinel.
            # Original 0381c rejects only negative selector results.
            return bytes(data)
        if token >= 0xE0:
            if token > 0xEC:
                raise ValueError(f"Unknown predicate {token:#x} at {address + offset:#x}")
            # E1's final operand has the same bounded direction/attack domain.
            if token == 0xE1 and not (last <= 19 or 0x40 <= last <= 0xDF):
                raise ValueError(f"Invalid E1 pattern {last:#x} at {address + offset:#x}")
        elif not (token <= 19 or 0x40 <= token <= 0xDF):
            raise ValueError(f"Invalid input token {token:#x} at {address + offset:#x}")
    raise ValueError(f"Unterminated command at {address:#x}")


def extract(image, characters=CHARACTERS):
    if (
        not characters
        or len(set(characters)) != len(characters)
        or any(c not in CHARACTERS for c in characters)
    ):
        raise ValueError(f"Unsupported character set: {characters}")
    # Confirm the exact dispatch owners used to interpret the private data.
    for opcode, address in {
        6: 0x880069FC,
        10: 0x88006B8C,
        41: 0x88007538,
        43: 0x88007610,
        57: 0x88007580,
        60: 0x880079B4,
    }.items():
        if image.u32(0x88033900 + opcode * 4) != address:
            raise ValueError(f"Unexpected script dispatch target for opcode {opcode}")
    predicates = (
        0x88005F64,
        0x88005FF0,
        0x8800606C,
        0x880061E4,
        0x8800620C,
        0x88006064,
        0x880061DC,
        0x88006230,
        0x880060E8,
        0x88006104,
        0x88005FAC,
        0x8800624C,
        0x88006268,
    )
    for index, address in enumerate(predicates):
        if image.u32(0x880062B0 + index * 4) != address:
            raise ValueError(f"Unexpected command predicate target {index + 0xE0:#x}")

    programs, groups, candidates, tables = {}, [], [], []
    for character in characters:
        character_tables = []
        for stance in STANCES:
            address = image.pointer(0x88033B2C + character * 16 + stance * 4)
            first_group = len(groups)
            for _ in range(64):
                mask, count, release, hold = image.read(address, 4)
                if count == 0:
                    if mask or release or hold:
                        raise ValueError(f"Nonzero command sentinel at {address:#x}")
                    break
                if not 0 < mask <= 0x3F or release not in (0, 1):
                    raise ValueError(f"Invalid command group at {address:#x}")
                first_candidate = len(candidates)
                for index in range(count):
                    slot = address + 4 + index * 4
                    if character == 11 and slot == 0x8807E2FC:
                        # Original held-LK release reaches this null slot,
                        # rejects the attempt, then continues the declared
                        # table walk. Keep its place/count, including overlap
                        # with crouching rows. No synthetic command bytes.
                        # The Eyedol command investigation records this case as D79.
                        assert image.u32(slot) == 0
                        target = 0
                        programs[target] = b""
                    else:
                        target = image.pointer(slot)
                    if target not in programs:
                        programs[target] = program(image, target)
                    candidates.append(target)
                groups.append((mask, release, hold, first_candidate, count))
                address += 4 + count * 4
            else:
                raise ValueError(f"Unterminated command table for {character}/{stance}")
            character_tables.append((first_group, len(groups) - first_group))
        tables.append(character_tables)

    # First real gate list begins immediately after each table. Slot zero is a
    # self-pointer: retain its actual pointer-byte list rather than inventing an
    # empty gate. Padding beyond the table must not be evaluated by the matcher.
    gates, gate_lengths, permission_intervals = [], [], []
    for character in characters:
        expected_count = GATE_COUNTS[CHARACTERS.index(character)]
        table = image.pointer(0x88033D44 + character * 4)
        first_list = image.pointer(table + 4)
        if image.pointer(table) != table or first_list != table + expected_count * 4:
            raise ValueError(f"Unexpected gate-table extent for character {character}")
        intervals = [(table, table + expected_count * 4)]
        character_gates, lengths = [], []
        for index in range(24):
            bits = bytearray(32)
            if index < expected_count:
                address = image.pointer(table + index * 4)
                for offset in range(256):
                    value = image.read(address + offset, 1)[0]
                    if not value:
                        lengths.append(offset)
                        intervals.append((address, address + offset + 1))
                        break
                    bits[value // 8] |= 1 << (value % 8)
                else:
                    raise ValueError(f"Unterminated action gate at {address:#x}")
            character_gates.append(bytes(bits))
        gates.append(character_gates)
        gate_lengths.append(lengths)
        start, end, expected_hash = PERMISSION_SPANS[character]
        if (
            merged_intervals(intervals) != [[start, end]]
            or hashlib.sha256(image.read(start, end - start)).hexdigest() != expected_hash
        ):
            raise ValueError(f"Unsupported permission bytes/extent for character {character}")
        permission_intervals.extend(intervals)
        root_word = 0x88033D44 + character * 4
        permission_intervals.append((root_word, root_word + 4))

    permission_bytes, permission_segments = bytearray(), []
    for start, end in merged_intervals(permission_intervals):
        permission_segments.append((start, len(permission_bytes), end - start))
        permission_bytes.extend(image.read(start, end - start))

    addresses = sorted(programs)
    expected_programs = sum(PROGRAM_COUNTS[CHARACTERS.index(c)] for c in characters) + int(
        0 in programs
    )
    if len(addresses) != expected_programs:
        raise ValueError(
            f"Expected {expected_programs} unique scoped programs, found {len(addresses)}"
        )
    indices = {address: index for index, address in enumerate(addresses)}
    packed, records, opcodes = bytearray(), [], Counter()
    for address in addresses:
        data = programs[address]
        records.append((address, len(packed), len(data)))
        packed.extend(data)
        opcodes.update(data[::3])
    return {
        "bytes": packed,
        "programs": records,
        "candidates": [indices[address] for address in candidates],
        "groups": groups,
        "tables": tables,
        "gates": gates,
        "gate_lengths": gate_lengths,
        "permission_bytes": permission_bytes,
        "permission_segments": permission_segments,
        "characters": tuple(characters),
        "gate_counts": tuple(GATE_COUNTS[CHARACTERS.index(c)] for c in characters),
        "radius": image.read(0x88033E96, 12),
        "opcode_counts": {f"0x{k:02x}": v for k, v in sorted(opcodes.items())},
    }


def byte_rows(data, width=24):
    return [
        ",".join(f"0x{v:02x}" for v in data[i : i + width]) + ","
        for i in range(0, len(data), width)
    ]


def header(data, source_hash):
    lines = [
        "/* Private arcade data; generated by tools/assets/extract_commands.py. Do not publish. */",
        f"/* Source RAM SHA256: {source_hash} */",
        "#ifndef KI_GENERATED_COMMAND_DATA_H",
        "#define KI_GENERATED_COMMAND_DATA_H",
        "#include <stdint.h>",
        "/* CmdProgram, CmdGroup and CmdTable are declared by the consumer. */",
        "static const uint8_t cmd_bytes[] = {",
    ]
    lines.extend(byte_rows(data["bytes"]))
    lines.append("};\nstatic const CmdProgram cmd_programs[] = {")
    lines.extend(
        f"{{0x{address:08x}u,{offset},{length}}}," for address, offset, length in data["programs"]
    )
    lines.append("};\nstatic const unsigned cmd_candidates[] = {")
    candidates = data["candidates"]
    lines.extend(
        ",".join(map(str, candidates[i : i + 24])) + "," for i in range(0, len(candidates), 24)
    )
    lines.append("};\nstatic const CmdGroup cmd_groups[] = {")
    lines.extend("{" + ",".join(map(str, group)) + "}," for group in data["groups"])
    count = len(data["characters"])
    lines.append(f"}};\nstatic const CmdTable cmd_tables[{count}][3] = {{")
    lines.extend(
        "{" + ",".join("{" + ",".join(map(str, table)) + "}" for table in tables) + "},"
        for tables in data["tables"]
    )
    lines.append(
        "};\nstatic const unsigned cmd_characters[] = {"
        + ",".join(map(str, data["characters"]))
        + "};"
    )
    lines.append(
        "static const unsigned cmd_gate_counts[] = {"
        + ",".join(map(str, data["gate_counts"]))
        + "};"
    )
    lines.append(f"static const uint8_t cmd_gate_members[{count}][24][32] = {{")
    for gates in data["gates"]:
        lines.append("{")
        lines.extend("{" + ",".join(f"0x{v:02x}" for v in bits) + "}," for bits in gates)
        lines.append("},")
    lines.append(f"}};\nstatic const uint8_t cmd_radius[{len(data['radius'])}] = {{")
    lines.extend(byte_rows(data["radius"]))
    lines.append("};")
    # Keep every older declaration byte-identical; append before the end guard.
    lines.extend(
        [
            "/* Source-exact accepted permission bytes; shared command owner.",
            " * 1660 default bytes also occur in combat script banks.",
            " * No unrestricted A8 index or adjacent-memory acceptance. */",
            "typedef struct { uint32_t address; unsigned offset,length; } CmdPermissionRawSegment;",
            "static const uint8_t cmd_permission_bytes[] = {",
        ]
    )
    lines.extend(byte_rows(data["permission_bytes"]))
    lines.append("};\nstatic const CmdPermissionRawSegment cmd_permission_segments[] = {")
    lines.extend(
        f"{{0x{address:08x}u,{offset},{length}}},"
        for address, offset, length in data["permission_segments"]
    )
    lines.extend(["};", "#endif", ""])
    return "\n".join(lines).encode("ascii")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", type=Path, default=arcade_ram.MAIN)
    parser.add_argument("--output", type=Path, default=ROOT / "build/generated/command_data.h")
    args = parser.parse_args()
    raw = args.ram.read_bytes()
    source_hash = hashlib.sha256(raw).hexdigest()
    data = extract(Image(raw))
    output = header(data, source_hash)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(output)
    print(
        json.dumps(
            {
                "input": str(args.ram.resolve()),
                "input_sha256": source_hash,
                "characters": list(CHARACTERS),
                "stances": list(STANCES),
                "programs": len(data["programs"]),
                "program_bytes": len(data["bytes"]),
                "groups": len(data["groups"]),
                "candidates": len(data["candidates"]),
                "tables": data["tables"],
                "gate_counts": list(GATE_COUNTS),
                "gate_zero_list_lengths": [lengths[0] for lengths in data["gate_lengths"]],
                "permission_raw_bytes": len(data["permission_bytes"]),
                "permission_raw_segments": data["permission_segments"],
                "permission_raw_sha256": hashlib.sha256(data["permission_bytes"]).hexdigest(),
                "radius": list(data["radius"]),
                "opcode_counts": data["opcode_counts"],
                "output": str(args.output.resolve()),
                "output_sha256": hashlib.sha256(output).hexdigest(),
            },
            separators=(",", ":"),
        )
    )


if __name__ == "__main__":
    main()
