#!/usr/bin/env python3
"""Generate private selection and planar clock inputs from the v1.5d assets.

Store disk geometry and sprite run lengths, without colors, transfer times,
actor choices or per-tick schedules. Each camera phase uses the number of
odd motion displacements from its original map.
"""

import argparse
import hashlib
from pathlib import Path
import struct
import tempfile

import arcade_ram
from build_selection_movies import NATIVE_CURSOR


def groups(bank, offset):
    count = 0
    while struct.unpack_from("<I", bank, offset)[0]:
        size = struct.unpack_from("<I", bank, offset + 4)[0]
        if size < 8 or offset + size > len(bank):
            raise ValueError("Invalid fighter group size")
        offset += size
        count += 1
    return count


def scenery(bank):
    # Preserve row offsets and run headers for the normal clipping walker.
    frames = bank[2]
    data = bytearray(len(bank))
    data[: 8 + frames * 4] = bank[: 8 + frames * 4]
    for frame in range(frames):
        base = struct.unpack_from("<I", bank, 8 + frame * 4)[0]
        rows = struct.unpack_from("<H", bank, base + 6)[0]
        data[base : base + 8] = bank[base : base + 8]
        pos = base + 8
        for _ in range(rows):
            end = pos + bank[pos]
            data[pos] = bank[pos]
            pos += 1
            while pos < end:
                data[pos : pos + 3] = bank[pos : pos + 3]
                pos += 3 + bank[pos + 2]
            if pos != end or end > len(bank):
                raise ValueError("Invalid Castle scenery row")
    return data


def motion(bundle):
    maps = 4 + struct.unpack_from("<I", bundle, 4)[0]
    count = struct.unpack_from(">I", bundle, maps + 8)[0]
    if count != 99:
        raise ValueError("Unexpected planar motion map count")
    keys = []
    for i in range(count + 1):
        entry = 8 + 4 * i
        frame = entry + struct.unpack_from("<I", bundle, entry)[0]
        flag = struct.unpack_from("<h", bundle, frame)[0]
        if flag not in (-1, 0):
            raise ValueError("Invalid planar frame type")
        keys.append(int(flag != 0))
    odd = []
    for offset in struct.unpack_from(f">{count}I", bundle, maps + 12):
        values = struct.unpack_from("1200b", bundle, maps + offset)
        odd.extend(sum(((v * phase) >> 3) & 1 for v in values) for phase in range(1, 8))
    return keys, odd


def tile_phases(bundle):
    # Each horizontal tile chooses a path from bit 3 of displacement
    # times phase. Keep just the low four bits per tile in scan order.
    maps = 4 + struct.unpack_from("<I", bundle, 4)[0]
    count = struct.unpack_from(">I", bundle, maps + 8)[0]
    packed = bytearray()
    for offset in struct.unpack_from(f">{count}I", bundle, maps + 12):
        tiles = struct.unpack_from("1200B", bundle, maps + offset)
        packed.extend((x & 15) | ((y & 15) << 4) for x, y in zip(tiles[::2], tiles[1::2]))
    return packed


def temple_rows(bundle, camera):
    # 30B4C loads one displacement per eight-pixel tile. An odd
    # displacement takes the longer horizontal interpolation branch.
    maps = 4 + struct.unpack_from("<I", bundle, 4)[0]
    index, phase = divmod(camera, 8)
    if not phase or index >= struct.unpack_from(">I", bundle, maps + 8)[0]:
        raise ValueError("Unexpected Mountain Temple opening camera")
    start = maps + struct.unpack_from(">I", bundle, maps + 12 + 4 * index)[0]
    tiles = struct.unpack_from("1200b", bundle, start)
    return [sum(((d * phase) >> 3) & 1 for d in tiles[i:i + 40]) for i in range(0, 1200, 40)]


def extract(ram_path, disk_path):
    ram = ram_path.read_bytes()
    arcade_ram.check_main(ram)
    with disk_path.open("rb") as disk:
        identity = hashlib.sha1()
        for chunk in iter(lambda: disk.read(1 << 20), b""):
            identity.update(chunk)
        if identity.hexdigest() != "a37a2c5e52ea936a715210d237874dd573bb002f":
            raise ValueError("Expected the v1.5d arcade disk")

        def read(lba, sectors):
            disk.seek(lba * 512)
            data = disk.read(sectors * 512)
            if len(data) != sectors * 512:
                raise ValueError("Truncated disk bank")
            return data

        props = struct.unpack_from("<IH", ram, 0xE37C + 8)
        bank = read(*props)
        # The stationary prop follows the animated scenery. Both groups
        # use offsets relative to their own header.
        split = struct.unpack_from("<I", bank, 4)[0]
        if not 12 <= split <= len(bank) - 12 or struct.unpack_from("<HH", bank, split) != (2, 1):
            raise ValueError("Missing Castle stationary prop")
        runs = scenery(bank[:split]) + scenery(bank[split:])
        maps = []
        for index in (1, 3, 10, 12, 14, 15):
            stage = struct.unpack_from("<II", ram, 0xE230 + 16 * index)
            divisor = struct.unpack_from("<H", ram, 0xE424 + 2 * index)[0]
            if not divisor:
                raise ValueError(f"Missing camera divisor for stage {index}")
            bundle = read(*stage)
            keys, odd = motion(bundle)
            maps.append((index, divisor, keys, odd))
            if index == 1:
                interior = tile_phases(bundle)
            if index == 12:
                altar = tile_phases(bundle)
            if index == 3:
                rows = temple_rows(bundle, (264 << 8) // divisor)
        for i in range(3):
            kernel = struct.unpack_from("<I", ram, 0x356E8 + 4 * i)[0] - 0x88000000
            if not 0 <= kernel <= len(ram) - 4 or struct.unpack_from("<I", ram, kernel)[0] != 3:
                raise ValueError("Unexpected rooftop texture filter")

        def fighter(index):
            lba, sectors, offset = struct.unpack_from("<III", ram, 0xD86C + 12 * index)
            bank = read(lba, sectors)
            return lba, sectors, groups(bank, 0) + groups(bank, offset)

        # The final portrait load leaves the disk head at the end of
        # the right clip. Index transfers by native character.
        portraits = []
        for actor in NATIVE_CURSOR:
            lba, count, one, zero = struct.unpack_from("<4I", ram, 0x3D540 + (13 + actor) * 16)
            if (one, zero) != (1, 0) or not count or lba + count > 560 * 419:
                raise ValueError(f"Invalid portrait transfer for actor {actor}")
            portraits.append((lba, count))

        # Direct selection with TJ in slot zero, using disk indices.
        first = fighter(1)
        profiles = []
        for stage_id, opponent in (
            (1, 7), (3, 4), (5, 3), (6, 2), (7, 8), (8, 6), (10, 0), (12, 9), (14, 10), (15, 5), (20, 10)
        ):
            stage = struct.unpack_from("<II", ram, 0xE230 + 16 * stage_id)
            # E16C aliases the boss Canyon layout only after the first transfer is selected.
            layout = 5 if stage_id == 20 else stage_id
            props = struct.unpack_from("<IH", ram, 0xE37C + 8 * layout)
            profiles.append((stage_id, opponent, *stage, *props, *first, *fighter(opponent)))

    lines = ["/* Private generated timing inputs. */", "#pragma once", "#include <stdint.h>"]
    lines.append("static const uint32_t ki_portrait_transfers[][2] = {")
    for lba, count in portraits:
        lines.append(f"{{{lba},{count}}},")
    lines.append("};")
    lines.append("static const uint32_t ki_selection_profiles[][12] = {")
    for profile in profiles:
        lines.append("{" + ",".join(map(str, profile)) + "},")
    lines.extend(["};", "#define ki_castle_transfers (ki_selection_profiles[0] + 2)"])
    lines.extend([
        "static const struct {",
        "    uint16_t divisor, odd[99 * 7];",
        "    uint8_t keys[100];",
        "} ki_planar_motion[16] = {",
    ])
    for index, divisor, keys, odd in maps:
        lines.append(f"[{index}] = {{ {divisor}, {{")
        for i in range(0, len(odd), 24):
            lines.append(",".join(map(str, odd[i : i + 24])) + ",")
        lines.extend(["}, {", ",".join(map(str, keys)), "} },"])
    lines.extend([
        "};",
        "#define ki_castle_keys (ki_planar_motion[1].keys)",
        "#define ki_castle_odd (ki_planar_motion[1].odd)",
    ])
    for name, bits, values in (
        ("stages", 8, ram[0xE528:0xE554]),
        ("temple_rows", 8, rows),
        ("altar_tiles", 8, altar),
        ("interior_tiles", 8, interior),
        ("runs", 8, runs),
    ):
        lines.append(f"static const uint{bits}_t ki_castle_{name}[] = {{")
        for i in range(0, len(values), 24):
            lines.append(",".join(map(str, values[i : i + 24])) + ",")
        lines.append("};")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", type=Path, default=arcade_ram.MAIN)
    parser.add_argument("--disk", type=Path, default=arcade_ram.DISK)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    data = extract(args.ram, args.disk)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode="w", dir=args.output.parent, delete=False) as f:
        f.write(data)
    Path(f.name).replace(args.output)


if __name__ == "__main__":
    main()
