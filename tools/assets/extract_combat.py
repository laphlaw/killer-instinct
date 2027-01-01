#!/usr/bin/env python3
"""Extract original basic-action scripts and collision silhouettes. Private generated bank."""

from pathlib import Path
import argparse, struct, hashlib, json

ROOT = Path(__file__).resolve().parents[2]
# While it runs, the arcade rebuilds fade tables here from the tables that
# follow (code at 0x88031504 and 0x880315c8), so a RAM snapshot holds the fade
# in progress when it was taken. The start of character 1's script window
# overlaps them. No script reads them: zero them so every snapshot gives the
# same header.
FADE_TABLES = (0x88041370, 0x88041470)


def main(ram, output=None):
    r = ram.read_bytes()
    u = lambda a: struct.unpack_from("<I", r, a - 0x88000000)[0]
    out = [
        "/* Generated from private arcade RAM by tools/assets/extract_combat.py. Do not publish. */"
    ]
    # 0819C indexes by original fighter ID, including the unused slot zero.
    air_radius = r[0x33EC1 : 0x33EC1 + 12]
    out.append(
        "static const unsigned char air_wait_radius[] = {" + ",".join(map(str, air_radius)) + "};"
    )
    # Scripts start at an action, reaction, guard or crouch-pose root, jump to
    # absolute addresses they hold, and branch back at most 255 bytes. No root
    # and no address held in a script window lies in the fade tables, and
    # character 1's lowest root, its crouch pose at 0x88041587, is more than
    # 255 bytes past them.
    roots = [u(u(0x88033AE0 + c * 4) + i * 8) for c, n in ((1, 114),) for i in range(n)]
    for table, rows, stride in ((0x88033B0C, 64, 8), (0x88033CEC, 10, 8)):
        roots += [u(u(table + c * 4) + i * stride) for c in range(1, 12) for i in range(rows)]
    roots += [u(0x88033C9C + c * 4) for c in range(11)]
    assert not any(FADE_TABLES[0] <= root < FADE_TABLES[1] for root in roots)
    window = [root for root in roots if 0x88041400 <= root < 0x88047400]
    assert min(window) == 0x88041587 and min(window) - 255 >= FADE_TABLES[1]
    for p, (start, end) in enumerate(
        (
            (0x88047400, 0x8804C000),
            (0x8805EF00, 0x88064600),
            (0x8806B200, 0x88070A00),
            (0x88041400, 0x88047400),
            (0x88076400, 0x8807C400),
            (0x88052E00, 0x88058800),
            (0x88058600, 0x8805EF00),
            (0x88065200, 0x8806B200),
            (0x88070A00, 0x880764E0),
            (0x8804C9B0, 0x88052E40),
            (0x8807C200, 0x8807E800),
        )
    ):
        out.append(f"static const unsigned char scripts{p}[] = {{")
        raw = bytearray(r[start - 0x88000000 : end - 0x88000000])
        lo, hi = max(start, FADE_TABLES[0]), min(end, FADE_TABLES[1])
        raw[lo - start : max(lo, hi) - start] = bytes(max(0, hi - lo))
        # Scan after zeroing, so a fade in progress cannot look like a pointer.
        assert not any(
            FADE_TABLES[0] <= int.from_bytes(raw[i : i + 4], "little") < FADE_TABLES[1]
            for i in range(len(raw) - 3)
        )
        out.extend(",".join(str(v) for v in raw[i : i + 32]) + "," for i in range(0, len(raw), 32))
        out.append("};")
    out.append(
        "static const uint32_t script_base[11]={0x88047400,0x8805ef00,0x8806b200,0x88041400,0x88076400,0x88052e00,0x88058600,0x88065200,0x88070a00,0x8804c9b0,0x8807c200};"
    )
    out.append(
        "static const unsigned char *const script_data[11]={scripts0,scripts1,scripts2,scripts3,scripts4,scripts5,scripts6,scripts7,scripts8,scripts9,scripts10};"
    )
    out.append(
        "static const unsigned script_size[11]={sizeof(scripts0),sizeof(scripts1),sizeof(scripts2),sizeof(scripts3),sizeof(scripts4),sizeof(scripts5),sizeof(scripts6),sizeof(scripts7),sizeof(scripts8),sizeof(scripts9),sizeof(scripts10)};"
    )
    # Orchid's opponent animation pointers in the character banks target these
    # two shared fighter scripts. Stop at the second script's terminal frame.
    shared_start, shared_end = 0x88034E50, 0x88034F3C
    assert (u(0x8806F074), u(0x8806F07C)) == (shared_start, 0x88034F12)
    assert r[0x34F10:0x34F12] == r[0x34F3A:0x34F3C] == b"\0\0"
    out.append(f"static const uint32_t script_shared_base = 0x{shared_start:08x}u;")
    out.append("static const unsigned char script_shared[] = {")
    shared = r[shared_start - 0x88000000 : shared_end - 0x88000000]
    out.extend(",".join(map(str, shared[i : i + 32])) + "," for i in range(0, len(shared), 32))
    out.append("};")
    assert u(0x88033AE0 + 6 * 4) + 108 * 8 == u(0x88033B0C + 6 * 4) == 0x88063800
    # Fulgore106's powered triple bolt creates action107 (table637F8,
    # script60EE4). Index108 begins its reaction table at63800; retain107.
    out.append("static const unsigned action_counts[11]={83,108,87,114,98,105,94,94,107,117,41};")
    out.append("static const KiActionDef action_defs[11][117]={")
    for c, count in (
        (2, 83),
        (6, 108),
        (8, 87),
        (1, 114),
        (9, 98),
        (4, 105),
        (5, 94),
        (7, 94),
        (10, 107),
        (3, 117),
        (11, 41),
    ):
        t = u(0x88033AE0 + c * 4)
        out.append("{")
        for i in range(count):
            # 06448 reads byte5 as an adaptive hint category; retain it without filtering.
            a, g, hint_category, f, combo = struct.unpack_from("<IBBBB", r, t - 0x88000000 + i * 8)
            out.append(f"{{0x{a:x},{g},{f},{combo},{hint_category}}},")
        out.append("},")
    out.append("};\nstatic const unsigned char guard_selection[11][22]={")
    for c in (2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11):
        table = u(0x88033CC0 + c * 4) - 0x88000000
        out.append("{" + ",".join(str(v) for v in r[table : table + 22]) + "},")
    out.append("};\nstatic const unsigned char guard_defs[11][10][8]={")
    for c in (2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11):
        table = u(0x88033CEC + c * 4) - 0x88000000
        out.append("{")
        for i in range(10):
            out.append("{" + ",".join(str(v) for v in r[table + i * 8 : table + i * 8 + 8]) + "},")
        out.append("},")
    out.append(
        "};\nstatic const unsigned char block_eligibility[32]={"
        + ",".join(str(v) for v in r[0x33F12:0x33F32])
        + "};"
    )
    # 0x8800934c uses byte indices with a 20-byte stride. Retain adjacent
    # original data for the complete byte-index domain, not a clamped matrix.
    eligibility = r[0x33F16 : 0x33F16 + 255 * 20 + 256]
    out.append("static const unsigned char hit_eligibility[] = {")
    out.extend(
        ",".join(map(str, eligibility[i : i + 32])) + "," for i in range(0, len(eligibility), 32)
    )
    out.append("};")
    # 097F4 advances by 48 halfwords for a special victim. Retain the full
    # byte-sized hit index from either base, including adjacent data.
    out.append(
        "static const uint16_t combo_damage_scale[304]={"
        + ",".join(map(str, struct.unpack_from("<304H", r, 0x33DCC)))
        + "};"
    )
    out.append("static const unsigned char fighter_front_orders[11][11]={")
    for c1 in (2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11):
        out.append(
            "{"
            + ",".join(
                str(r[0x353EB + r[0x353DF + c1] * 11 + r[0x353DF + c0]])
                for c0 in (2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11)
            )
            + "},"
        )
    out.append("};")
    # 078e8→07938: original target character stride16. Operands1..6 are
    # pressed-button enders;7..12 are their held-button release variants.
    out.append("static const unsigned char morph_enders[11][12]={")
    for c, count in (
        (2, 83),
        (6, 108),
        (8, 87),
        (1, 114),
        (9, 98),
        (4, 105),
        (5, 94),
        (7, 94),
        (10, 107),
        (3, 117),
        (11, 41),
    ):
        values = r[0x340AA + c * 16 + 1 : 0x340AA + c * 16 + 13]
        assert len(values) == 12 and all(0 < x < count for x in values)
        out.append("{" + ",".join(map(str, values)) + "},")
    out.append("};")
    out.append("static const unsigned char reaction_defs[11][64][8]={")
    for c in (2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11):
        table = u(0x88033B0C + c * 4) - 0x88000000
        out.append("{")
        for i in range(64):
            out.append("{" + ",".join(str(v) for v in r[table + i * 8 : table + i * 8 + 8]) + "},")
        out.append("},")
    out.append("};\nstatic const unsigned char hit_defs[11][128][32]={")
    for c in (2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11):
        table = u(0x88033BE8 + c * 4) - 0x88000000
        out.append("{")
        for i in range(128):
            out.append(
                "{" + ",".join(str(v) for v in r[table + i * 32 : table + i * 32 + 32]) + "},"
            )
        out.append("},")
    # 094dc..09508: attacker-specific fallback response, not a universal19.
    out.append(
        "};\nstatic const unsigned char knockdown_responses[11]={"
        + ",".join(str(r[0x34657 + c]) for c in (2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11))
        + "};"
    )
    out.append(
        "static const int16_t hit_scores[256]={"
        + ",".join(str(struct.unpack_from("<h", r, 0x346FE + i * 2)[0]) for i in range(256))
        + "};"
    )
    # Typed table extents: TJ/Fulgore end at guard tables, Sabre at gate pointers.
    out.append("static const unsigned hurt_counts[11]={6,6,7,6,6,5,5,5,6,4,4};")
    out.append("static const int16_t hurt_points[11][7][8]={")
    for c, count, end in (
        (2, 6, 0x4C7B4),
        (6, 6, 0x64F75),
        (8, 7, 0x70804),
        (1, 6, 0x4720F),
        (9, 6, 0x7C17B),
        (4, 5, 0x584A3),
        (5, 5, 0x5E110),
        (7, 5, 0x6B038),
        (10, 6, 0x7628B),
        (3, 4, 0x52B63),
        (11, 4, 0x7E588),
    ):
        a = u(0x88033D18 + c * 4) - 0x88000000
        assert a + count * 9 == end
        out.append("{")
        for i in range(count):
            n, *v = r[a + i * 9 : a + i * 9 + 9]
            assert n == 4
            v = [(x - 256 if x >= (128 if j % 2 == 0 else 65) else x) for j, x in enumerate(v)]
            out.append("{" + ",".join(str(x) for x in v) + "},")
        out.append("},")
    out.append("};")
    out.append(
        "static const unsigned char orbit_cosine[64]={"
        + ",".join(map(str, r[0xC528:0xC568]))
        + "};"
    )
    out.append("static const int16_t orbit_geometry[3][3]={")
    for i in (1, 2, 3):
        out.append("{" + ",".join(map(str, struct.unpack_from("<3h", r, 0x500C + i * 8))) + "},")
    out.append("};")
    # 04b24..04b60: default CD0 impact rows; direct command, not character selector.
    assert struct.unpack_from("<I", r, 0x34214)[0] == struct.unpack_from("<I", r, 0x3421C)[0] == 0
    out.append(
        "static const uint16_t projectile_impact_commands[2]={"
        + ",".join(str(struct.unpack_from("<H", r, a)[0]) for a in (0x34218, 0x34220))
        + "};"
    )
    # Exact source3 pointer words, original IDs1..11; ID11 aliases33CC4.
    out.append("/* Source [0x88033c9c,0x88033cc8): eleven crouch root words. */")
    out.append(
        "static const uint32_t crouch_pose_roots[11]={"
        + ",".join(f"0x{u(0x88033C98 + c * 4):08x}u" for c in range(1, 12))
        + "};"
    )
    target = output or ROOT / "build/generated/combat_data.h"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text("\n".join(out) + "\n")
    print(
        json.dumps(
            {
                "source": str(ram),
                "sha256": hashlib.sha256(r).hexdigest(),
                "script_bytes": 0x4C000
                - 0x47400
                + 0x64600
                - 0x5EF00
                + 0x70A00
                - 0x6B200
                + 0x47400
                - 0x41400
                + 0x7C400
                - 0x76400
                + 0x58800
                - 0x52E00
                + 0x5EF00
                - 0x58600
                + 0x6B200
                - 0x65200
                + 0x764E0
                - 0x70A00
                + 0x52E40
                - 0x4C9B0
                + 0x7E800
                - 0x7C200,
                "output": str(target),
            }
        )
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", type=Path, help="Main RAM snapshot")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.ram is None:
        import arcade_ram

        args.ram = arcade_ram.MAIN
    main(args.ram, args.output)
