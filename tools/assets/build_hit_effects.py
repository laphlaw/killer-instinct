#!/usr/bin/env python3
"""Preserve original transient-effect RLE groups, palettes and VM data verbatim."""

import struct, json, hashlib, argparse
from pathlib import Path

import arcade_ram

ROOT = Path(__file__).resolve().parents[2]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--ram", type=Path, default=arcade_ram.MAIN, help="Main RAM snapshot")
    ap.add_argument("--output-root", type=Path, default=ROOT)
    ap.add_argument("--report", type=Path)
    args = ap.parse_args()
    output = args.output_root
    r = args.ram.read_bytes()
    blob = bytearray()
    rows = []
    offsets = {}

    def add(name, data):
        while len(blob) % 8:
            blob.append(0)
        off = len(blob)
        blob.extend(data)
        offsets[name] = off
        rows.append(f"#define KI_FX_{name} {off}u")
        return off

    add("SCRIPTS", r[0x5E310:0x5E900])
    add("BLOOD_DEFS", r[0x3422A:0x343A6])
    add("BLOOD_BONUS", r[0x343A6 : 0x343A6 + 16])
    add("ANATOMY", r[0x3441A : 0x3441A + 51] + r[0x344E6 : 0x344E6 + 51])
    add("FLASH_TYPES", r[0xA740:0xA750])
    add("COSINES", r[0xC528:0xC568])
    add("BLOOD_PALETTES", r[0x90100 + 68 * 256 : 0x90100 + 70 * 256])
    add(
        "FLASH_PALETTES",
        b"".join(
            r[p - 0x88000000 : p - 0x88000000 + 64] for p in struct.unpack_from("<14I", r, 0x34714)
        ),
    )
    add("STATUS_DEFS", r[0x34610:0x34690])
    add("STATUS_COLORS", r[0x34647:0x34657])
    add("PARTICLE_DEFS", r[0xA726 : 0xA726 + 256 * 6])
    add(
        "PARTICLE_PALETTES",
        b"".join(
            r[p - 0x88000000 - 32 : p - 0x88000000 + 64]
            for p in struct.unpack_from("<14I", r, 0x34714)
        ),
    )
    entries = []
    blood57 = trail = None
    p = 0x94E00
    while p < 0xA0000:
        group, count = r[p], r[p + 2]
        size = struct.unpack_from("<I", r, p + 4)[0]
        if not size or size > 100000:
            break
        if group in [1, 6, 10, 50, 51, 54, 56]:
            entries.append((group, add("GROUP_" + str(group), r[p : p + size]), size, count))
        if group == 57:
            blood57 = r[p : p + size]
        if group == 62:
            trail = r[p : p + size]
        p += size
    # Append Sabrewulf anatomy; preserve all existing byte offsets and payload.
    a = struct.unpack_from("<I", r, 0x343B4 + 8 * 4)[0] - 0x88000000
    add("ANATOMY_SABREWULF", r[a : a + 51])
    a = struct.unpack_from("<I", r, 0x343B4 + 1 * 4)[0] - 0x88000000
    add("ANATOMY_JAGO", r[a : a + 51])
    a = struct.unpack_from("<I", r, 0x343B4 + 9 * 4)[0] - 0x88000000
    add("ANATOMY_ORCHID", r[a : a + 51])
    a = struct.unpack_from("<I", r, 0x343B4 + 4 * 4)[0] - 0x88000000
    add("ANATOMY_THUNDER", r[a : a + 51])
    a = struct.unpack_from("<I", r, 0x343B4 + 5 * 4)[0] - 0x88000000
    add("ANATOMY_GLACIUS", r[a : a + 51])
    a = struct.unpack_from("<I", r, 0x343B4 + 7 * 4)[0] - 0x88000000
    add("ANATOMY_CINDER", r[a : a + 51])
    a = struct.unpack_from("<I", r, 0x343B4 + 10 * 4)[0] - 0x88000000
    add("ANATOMY_RIPTOR", r[a : a + 51])
    a = struct.unpack_from("<I", r, 0x343B4 + 3 * 4)[0] - 0x88000000
    add("ANATOMY_SPINAL", r[a : a + 51])
    add("RESOURCE_ANGLES", r[0x57D7:0x5817])  # 056fc: count*8 + skull ordinal.
    # Mode2 geometry uses static actors, not the advanced clock218 capture.
    assert len(r) == 8388608 and struct.unpack_from("<5I", r, 0x35008) == (
        4,
        0x8803501C,
        0x88035064,
        0x880350AC,
        0x880350F4,
    )
    seed = r[0x3501C:0x3513C]
    assert len(seed) == 4 * 18 * 4
    for i in range(4):
        q = struct.unpack_from("<18i", seed, i * 72)
        assert q[1] == q[3] == q[12] == q[13] == q[14] == q[16] == 0
        assert 0 <= q[5] < 256 and 0 <= q[8] < 256 and q[11] == 1
    add("CANYON_ACTORS", seed)
    frames = r[0x19CD4:0x19CFD]
    assert len(frames) == 41 and all(v <= 40 for v in frames)
    add("CANYON_FRAME_MAP", frames)
    # Cinder type2 particles use the next common group after6. Append it so
    # every existing effect/anatomy/geometry byte offset remains unchanged.
    p = 0x94E00
    while r[p] != 200:
        size = struct.unpack_from("<I", r, p + 4)[0]
        assert 8 <= size < 100000
        p += size
        assert p < 0xA0000
    size = struct.unpack_from("<I", r, p + 4)[0]
    assert r[p + 2] == 5 and size == 1400
    entries.append((200, add("GROUP_200", r[p : p + size]), size, r[p + 2]))
    # Spinal Ultimate94's type30 uses global script28 beyond the legacy prefix.
    # Append the bounded source interval; never shift existing bank offsets.
    add("SCRIPT_28", r[0x5E900:0x5E9A0])
    rows.append("#define KI_FX_SCRIPT_28_BYTES 160u")
    # Exact source-address admission for the checked constructor, including aliases.
    # Append only the missing Eyedol prefix; its final8 bytes already map STATUS_DEFS.
    assert len(blob) == 35856
    old = bytes(blob)
    add("ANATOMY_EYEDOL_PREFIX", r[0x345E5:0x34610])
    rows.append("#define KI_FX_ANATOMY_EYEDOL_PREFIX_BYTES 43u")
    assert bytes(blob[:35856]) == old and len(blob) == 35899
    # The 63 descriptors end at script 1. The tail ends at script 62's
    # backward branch, before the next character bank at 5ef00.
    effect_roots = [struct.unpack_from("<I", r, 0x5E310 + i * 8)[0] for i in range(63)]
    assert min(effect_roots) == 0x8805E310 + 63 * 8 == 0x8805E508
    assert max(effect_roots) == effect_roots[62] == 0x8805EEAA
    assert (
        r[0x5EEF4:0x5EEF6] == b"\x00\x07" and struct.unpack_from("<I", r, 0x5EEF8)[0] == 0x8805EEF2
    )
    tail = r[0x5E9A0:0x5EEFC]
    add("FINISHER_SCRIPTS", tail)
    rows.append(f"#define KI_FX_FINISHER_SCRIPTS_BYTES {len(tail)}u")
    rows.append(f"#define KI_FX_SCRIPT_COUNT {len(effect_roots)}u")
    # Keep both missing groups in the private header. The fixed playable
    # bundle retains its existing byte offsets and digest.
    if not blood57 or len(blood57) != 692 or blood57[2] != 7:
        raise ValueError("Invalid group 57 blood animation")
    for frame in range(blood57[2]):
        offset = struct.unpack_from("<I", blood57, 8 + frame * 4)[0]
        if not 8 + 4 * blood57[2] <= offset <= len(blood57) - 8:
            raise ValueError("Invalid blood frame offset")
    assert trail and len(trail) == struct.unpack_from("<I", trail, 4)[0]
    trail_palette = struct.unpack_from("<128H", r, 0x90100 + 41 * 256)
    pointers = struct.unpack_from("<12I", r, 0x343B4)
    names = [
        "",
        "ANATOMY_JAGO",
        "ANATOMY",
        "ANATOMY_SPINAL",
        "ANATOMY_THUNDER",
        "ANATOMY_GLACIUS",
        "ANATOMY",
        "ANATOMY_CINDER",
        "ANATOMY_SABREWULF",
        "ANATOMY_ORCHID",
        "ANATOMY_RIPTOR",
    ]
    spans = [(0x8803422A, offsets["BLOOD_DEFS"], 380), (0x880343A6, offsets["BLOOD_BONUS"], 16)]
    spans += [(pointers[k], offsets[names[k]] + (51 if k == 6 else 0), 51) for k in range(1, 11)]
    spans.append((0x88034610, offsets["STATUS_DEFS"], 128))
    spans += [
        (p - 32, offsets["PARTICLE_PALETTES"] + i * 96, 96)
        for i, p in enumerate(struct.unpack_from("<14I", r, 0x34714))
    ]
    spans.append((pointers[11], offsets["ANATOMY_EYEDOL_PREFIX"], 43))
    assert len(spans) == 28 and pointers[11] == 0x880345E5
    for source, offset, length in spans:
        assert (
            r[source - 0x88000000 : source - 0x88000000 + length] == blob[offset : offset + length]
        )
    source_rows = [
        "typedef struct { unsigned source,offset,bytes; } KiEffectSourceSpan;",
        "static const unsigned ki_effect_anatomy_sources[] = {0,"
        + ",".join(f"0x{p:08x}u" for p in pointers[1:])
        + "};",
        "static const KiEffectSourceSpan ki_effect_source_spans[] = {",
        *[f" {{0x{source:08x}u,{offset}u,{length}u}}," for source, offset, length in spans],
        "};",
    ]
    # Keep the existing desktop and N64 banks byte-compatible.
    riptor_blood = struct.unpack_from("<128H", r, 0x90100 + 72 * 256)
    rows = [
        "/* Generated by tools/assets/build_hit_effects.py. Do not commit generated data. */",
        "#ifndef KI_HIT_EFFECTS_DATA_H",
        "#define KI_HIT_EFFECTS_DATA_H",
        *rows,
        "static const unsigned short ki_riptor_blood_palette[128] = {"
        + ",".join(map(str, riptor_blood))
        + "};",
        "static const unsigned char ki_blood_group_57[] = {"
        + ",".join(map(str, blood57))
        + "};",
        "static const unsigned char ki_sabrewulf_trail_group[] = {"
        + ",".join(map(str, trail))
        + "};",
        "static const unsigned short ki_sabrewulf_trail_palette[128] = {"
        + ",".join(map(str, trail_palette))
        + "};",
        f"#define KI_FX_BYTES {len(blob)}u",
        "typedef struct { unsigned group,offset,bytes,frames; } KiEffectGroup;",
        "static const KiEffectGroup ki_effect_groups[] = {",
        *[f" {{{g},{o},{b},{n}}}," for g, o, b, n in entries],
        "};",
        *source_rows,
        "#endif",
    ]
    for path in ("core/generated", "assets/generated"):
        (output / path).mkdir(parents=True, exist_ok=True)
    (output / "assets/generated/hit-effects.bin").write_bytes(blob)
    (output / "core/generated/hit_effects_data.h").write_text("\n".join(rows) + "\n")
    report = {
        "source": str(args.ram),
        "source_sha256": hashlib.sha256(r).hexdigest(),
        "generator_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        "prior_bytes": 35856,
        "prior_sha256": hashlib.sha256(old).hexdigest(),
        "source_spans": spans,
        "anatomy_sources": list(pointers[1:]),
        "append_source": [0x880345E5, 43],
        "bytes": len(blob),
        "sha256": hashlib.sha256(blob).hexdigest(),
        "groups": entries,
    }
    report_path = args.report or output / "build/verification/hit-effects-assets.json"
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2) + "\n")
    print(report)


if __name__ == "__main__":
    main()
