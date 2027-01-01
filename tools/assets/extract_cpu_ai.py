#!/usr/bin/env python3
"""Extract bounded original v1.5d AI strategy and auxiliary private bytes.

This is data storage, not an AI implementation or full-section inventory. The
strategy bank is the recovered root/list/program envelope, including original
padding and malformed pointers. No original strategies are repaired or renamed.
Auxiliary banks retain verified consumer domains, not complete AI data coverage.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import tempfile

import arcade_ram

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_OUTPUT = ROOT / "build/generated/cpu_ai_data.h"
BASE = 0x88000000
IMAGE_BYTES = 8 * 1024 * 1024
BANKS = (
    ("roots", 0x88033D9C, 0x88033DCC),
    # Include the policy lookahead after opcode 39 exits through the terminator.
    ("shared_category40", 0x88034F34, 0x88034F3A),
    # F29C also reads the byte following Eyedol's final terminal opcode.
    ("strategy_envelope", 0x8807E70C, 0x880849F4),
)
AUXILIARY_DOMAINS = (
    # name, start, end, conceptual source base, first index, last index, stride
    ("timed39_opponent_size", 0x88033E8C, 0x88033E97, 0x88033E8B, 1, 11, 1),
    ("opponent_spacing", 0x88033EAD, 0x88033EB8, 0x88033EAC, 1, 11, 1),
    ("selector_character_chance", 0x88033EEF, 0x88033EFA, 0x88033EEE, 1, 11, 1),
    ("selector_character_flags", 0x88033EFB, 0x88033F06, 0x88033EFA, 1, 11, 1),
    ("direct_queue_replacement", 0x88033F07, 0x88033F11, 0x88033F06, 1, 10, 1),
    ("fighter_opcode60_remap", 0x880353D3, 0x880353DE, 0x880353D3, 0, 10, 1),
    ("button_permutation", 0x8800F914, 0x8800F92C, 0x8800F914, 0, 23, 1),
    ("airborne_spacing_rows", 0x88010058, 0x88010084, 0x88010054, 1, 11, 4),
    ("timed39_action_range", 0x8801059C, 0x880105B2, 0x8801059A, 1, 11, 2),
    ("difficulty_rows", 0x8800055C, 0x880005AC, 0x8800055C, 0, 4, 16),
)
AUXILIARY_NOTES = (
    "timed39_opponent_size duplicates cmd_radius[0] byte0x88033e96 for independent addressing",
    "direct_queue_replacement has character1..10 bytes; original character11 bypasses it",
    "fighter_opcode60_remap retains operands0..10; original operands>=11 bypass remapping",
    "button_permutation retains all24 physical bytes; no arbitrary-mask termination claim",
    "airborne_spacing_rows retains all four bytes per row, including uninterpreted padding",
    "timed39_action_range character11 reads instruction bytes09 88 at0x880105b0..105b1",
    "difficulty_rows retains five operator rows with all16 progression columns; columns14/15 also supply signed bounds",
)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def extract(data):
    """Validate the pinned image before preparing any output."""
    if len(data) != IMAGE_BYTES:
        raise ValueError(f"Expected {IMAGE_BYTES} RAM bytes, got {len(data)}")
    digest = arcade_ram.check_main(data)

    def u32(address):
        return struct.unpack_from("<I", data, address - BASE)[0]

    roots = [u32(0x88033D9C + character * 4) for character in range(12)]
    lists = {}
    occurrences = 0
    invalid = []
    for character in range(1, 12):
        for category in range(1, 40):
            address = u32(roots[character] + category * 4)
            count = struct.unpack_from("<H", data, address - BASE)[0]
            pointers = [u32(address + 4 + index * 4) for index in range(count)]
            lists[address] = {"count": count, "pointers": pointers}
            occurrences += count
            for index, target in enumerate(pointers):
                if not BASE <= target < BASE + len(data):
                    invalid.append(
                        {
                            "character_id": character,
                            "category": category,
                            "candidate_index": index,
                            "target": target,
                        }
                    )
    # These are acceptance invariants from the independent research inventory.
    if len(lists) != 387 or occurrences != 1269:
        raise ValueError("Pinned strategy inventory differs from accepted counts")
    spans = BANKS + tuple((name, start, end) for name, start, end, *_ in AUXILIARY_DOMAINS)
    banks = [(name, start, end, data[start - BASE : end - BASE]) for name, start, end in spans]
    metadata = {
        "source_sha256": digest,
        "source_bytes": len(data),
        "scope": "Bounded original-address strategy/auxiliary storage; no AI behavior acceptance",
        "envelope_end_is_full_section_boundary": False,
        "root_words": 12,
        "valid_character_ids": list(range(1, 12)),
        "category_pointer_slots_per_valid_root": 39,
        "unique_counted_lists": len(lists),
        "candidate_pointer_occurrences": occurrences,
        "invalid_candidate_references_preserved": invalid,
        "auxiliary_bytes": sum(end - start for _, start, end, *_ in AUXILIARY_DOMAINS),
        "auxiliary_domains": [
            {
                "name": name,
                "conceptual_base": base,
                "index_first": first,
                "index_last": last,
                "stride_bytes": stride,
                "index_kind": (
                    "retained_physical_byte_offset"
                    if name == "button_permutation"
                    else "remapped_operand"
                    if name == "fighter_opcode60_remap"
                    else "operator_row"
                    if name == "difficulty_rows"
                    else "original_character_id"
                ),
            }
            for name, _, _, base, first, last, stride in AUXILIARY_DOMAINS
        ],
        "auxiliary_notes": list(AUXILIARY_NOTES),
        "banks": [
            {
                "name": name,
                "start": start,
                "end_exclusive": end,
                "bytes": len(raw),
                "sha256": sha256(raw),
            }
            for name, start, end, raw in banks
        ],
        "limits": [
            "Root slot0 and each root word0 are not accepted category pointers",
            "Category40 bypasses roots and uses shared script0x88034f34",
            "Counts, repeated candidates, aliases and invalid words1/2/3 are verbatim",
            "Malformed-target execution and preventing invariants remain unverified",
            "Permission data remains with the command owner; reachable A8 indices unresolved",
            "Orphan spacing setup0x88033eb8..33ec2 is excluded; entry reachability unproved",
            "CP0-sensitive RNG, interpreter and native integration are not implemented",
        ],
    }
    return banks, roots, metadata


def stage_setup(data, stage, roles):
    """E76C..E840 reads the stage from the initial actor table."""
    at = struct.unpack_from("<I", data, 0xE848 + 4 * stage)[0] - BASE
    count = struct.unpack_from("<I", data, at + 4)[0]
    if count != len(roles):
        raise ValueError(f"Unexpected stage {stage} actor count")
    rows = []
    for i in range(count):
        kind, position, x, z, y = struct.unpack_from("<BxBxiii", data, at + 8 + i * 20)
        if i >= 2 and not 1 <= position <= 32:
            raise ValueError(f"Unexpected stage {stage} painter position")
        rows.append((kind & 127, x, z, y, position, kind & 128))
    if [row[0] for row in rows] != roles:
        raise ValueError(f"Unexpected stage {stage} actor roles")
    return rows


def header(banks, roots, source_sha256, castle, flat, sweep):
    lines = [
        "/* Private original arcade data. Generated by tools/assets/extract_cpu_ai.py.",
        " * Do not publish. Bounded recovered envelope, not a full section extent.",
        " * Original aliases and malformed pointers are retained verbatim. */",
        "#ifndef KI_ORIGINAL_CPU_AI_DATA_H",
        "#define KI_ORIGINAL_CPU_AI_DATA_H",
        "#include <stddef.h>",
        "#include <stdint.h>",
        f'#define KI_ORIGINAL_CPU_AI_SOURCE_SHA256 "{source_sha256}"',
        "#define KI_ORIGINAL_CPU_AI_ROOT_ADDRESS UINT32_C(0x88033d9c)",
        "#define KI_ORIGINAL_CPU_AI_SHARED_CATEGORY40_ADDRESS UINT32_C(0x88034f34)",
        "#define KI_ORIGINAL_CPU_AI_VALID_CHARACTER_FIRST 1u",
        "#define KI_ORIGINAL_CPU_AI_VALID_CHARACTER_LAST 11u",
        "#define KI_ORIGINAL_CPU_AI_CATEGORY_FIRST 1u",
        "#define KI_ORIGINAL_CPU_AI_CATEGORY_LAST 39u",
        "#define KI_ORIGINAL_CPU_AI_CANDIDATE_HEADER_BYTES 4u",
        "#define KI_ORIGINAL_CPU_AI_CANDIDATE_COUNT_BYTES 2u",
        "#define KI_ORIGINAL_CPU_AI_CANDIDATE_POINTER_BYTES 4u",
        f"#define KI_ORIGINAL_CPU_AI_BANK_COUNT {len(banks)}u",
        f"#define KI_ORIGINAL_CPU_AI_AUXILIARY_BYTES "
        f"{sum(end - start for _, start, end, *_ in AUXILIARY_DOMAINS)}u",
        "typedef struct {",
        "    uint32_t original_address;",
        "    size_t size;",
        "    const uint8_t *bytes;",
        "} KiOriginalCpuAiDataBank;",
        "/* Slot0 is retained data, not an accepted actor-character root. */",
        "static const uint32_t ki_original_cpu_ai_character_roots[12] = {",
        "    " + ", ".join(f"UINT32_C(0x{root:08x})" for root in roots),
        "};",
    ]
    lines.append(f"static const int32_t ki_rooftop_sweep[] = {{{sweep[0]}, {sweep[1]}}};")
    # Keep scene setup distinct from the strategy VM's readable addresses.
    for name, rows in (("castle", castle), *flat.items()):
        lines.append(f"static const int32_t ki_cpu_ai_{name}_setup[{len(rows)}][6] = {{")
        for row in rows:
            lines.append("    {" + ", ".join(map(str, row)) + "},")
        lines.append("};")
    for note in AUXILIARY_NOTES:
        lines.append(f"/* {note}. */")
    lines.append("/* Retained coordinate domains below do not imply runtime index guards. */")
    for name, _, _, base, first, last, stride in AUXILIARY_DOMAINS:
        symbol = "KI_ORIGINAL_CPU_AI_" + name.upper()
        lines.extend(
            [
                f"#define {symbol}_CONCEPTUAL_BASE UINT32_C(0x{base:08x})",
                f"#define {symbol}_INDEX_FIRST {first}u",
                f"#define {symbol}_INDEX_LAST {last}u",
                f"#define {symbol}_STRIDE_BYTES {stride}u",
            ]
        )
    for name, start, end, raw in banks:
        lines.append(f"/* Original [0x{start:08x},0x{end:08x}); {len(raw)} bytes. */")
        lines.append(f"static const uint8_t ki_original_cpu_ai_{name}[] = {{")
        lines.extend(
            "    " + ",".join(str(value) for value in raw[offset : offset + 32]) + ","
            for offset in range(0, len(raw), 32)
        )
        lines.append("};")
    lines.extend(
        [
            "static const KiOriginalCpuAiDataBank "
            "ki_original_cpu_ai_banks[KI_ORIGINAL_CPU_AI_BANK_COUNT] = {"
        ]
    )
    for name, start, _, _ in banks:
        symbol = f"ki_original_cpu_ai_{name}"
        lines.append(f"    {{ UINT32_C(0x{start:08x}), sizeof({symbol}), {symbol} }},")
    lines.extend(["};", "#endif", ""])
    return "\n".join(lines)


def atomic_text(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="w",
            encoding="utf-8",
            newline="\n",
            dir=path.parent,
            prefix=f".{path.name}.",
            delete=False,
        ) as stream:
            temporary = Path(stream.name)
            stream.write(content)
        temporary.replace(path)
    finally:
        if temporary is not None and temporary.exists():
            temporary.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", type=Path, default=arcade_ram.MAIN, help="Main RAM snapshot")
    parser.add_argument(
        "--output",
        type=Path,
        default=DEFAULT_OUTPUT,
        help=f"Private generated header (default: {DEFAULT_OUTPUT})",
    )
    parser.add_argument("--report", type=Path, help="Optional private JSON provenance report")
    args = parser.parse_args()
    destinations = [args.output.resolve()]
    if args.report is not None:
        destinations.append(args.report.resolve())
    if args.ram.resolve() in destinations or len(set(destinations)) != len(destinations):
        parser.error("RAM, header and report paths must be distinct")
    try:
        data = args.ram.read_bytes()
        banks, roots, metadata = extract(data)
        # 177DC selects script 3 on the retained rooftop entrance.
        address = struct.unpack_from("<I", data, 0x35768 + 2 * 4)[0] - BASE
        sweep = struct.unpack_from("<5i", data, address)
        if sweep[2:] != (0, 1, 1) or not (0 < sweep[0] < 256 and 0 < sweep[1] < 65536):
            raise ValueError("Unexpected rooftop entrance script")
        castle = stage_setup(data, 1, [1, 1, 23, 23, 23, 24])
        flat = {
            name: stage_setup(data, stage, [1, 1])
            for stage, name in ((10, "shrine"), (12, "altar"), (14, "lava"), (15, "warehouse"))
        }
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))
    content = header(banks, roots, metadata["source_sha256"], castle, flat, sweep)
    metadata.update(
        {
            "source": str(args.ram.resolve()),
            "output": str(args.output.resolve()),
            "output_sha256": sha256(content.encode("utf-8")),
        }
    )
    atomic_text(args.output, content)
    if args.report is not None:
        atomic_text(args.report, json.dumps(metadata, indent=2) + "\n")
    print(json.dumps(metadata))


if __name__ == "__main__":
    main()
