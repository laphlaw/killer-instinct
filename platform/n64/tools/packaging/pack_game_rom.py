#!/usr/bin/env python3
"""Keep game assets outside the SummerCart menu's cartridge scratch regions."""

import argparse
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory


# The menu writes boot messages at 56 MiB. Its SD work area and ROM shadow
# start at 0x03fe0000, even for the EEPROM configuration observed on hardware.
MENU_LOG_START = 0x03800000
MENU_LOG_END = MENU_LOG_START + 4096
MENU_ROM_LIMIT = 0x03FE0000
DFS_ID = b"DragonFS 2.1\0"
DFS_ROOT_BYTES = (12 + len(DFS_ID) + 1) & ~1


def files_before_log(files, cursor, log_start):
    # Give each candidate a conservative, independent 16-byte slot. This
    # preserves PI alignment and makes the capacity independent of file order.
    capacity = (log_start - ((cursor + 15) & ~15)) // 16
    if not files or capacity <= 0:
        return set()
    slots = [((offset % 16) + size + 15) // 16 for offset, size in files]
    limit = (1 << (capacity + 1)) - 1
    reachable = [1]
    for slots_needed in slots:
        prior = reachable[-1]
        if slots_needed <= capacity:
            prior |= (prior << slots_needed) & limit
        reachable.append(prior)

    # Each bit represents a capacity reachable by a subset of the files.
    # Recover one subset for the highest reachable capacity.
    used = reachable[-1].bit_length() - 1
    chosen = set()
    for index in range(len(files) - 1, -1, -1):
        if not (reachable[index] >> used) & 1:
            chosen.add(files[index][0])
            used -= slots[index]
    return chosen


def reserve_log_page(dfs, start, end):
    assert dfs[12 : 12 + len(DFS_ID)] == DFS_ID
    (lookup,) = struct.unpack_from(">I", dfs, 8)
    count, names = struct.unpack_from(">II", dfs, lookup)
    entries = {}
    files = {}

    def read_directory(offset):
        while offset:
            assert offset not in entries and DFS_ROOT_BYTES <= offset < lookup
            next_entry, flags, pointer = struct.unpack_from(">III", dfs, offset)
            entry_end = (dfs.index(b"\0", offset + 12) + 2) & ~1
            entries[offset] = entry_end, next_entry, flags, pointer
            if flags >> 28 == 1:
                read_directory(pointer)
            else:
                assert flags >> 28 == 0 and pointer not in files
                files[pointer] = flags
            offset = next_entry

    read_directory(DFS_ROOT_BYTES)
    lookup_rows = [
        struct.unpack_from(">II", dfs, lookup + 16 + 16 * index) for index in range(count)
    ]
    assert len(files) == count and set(lookup_rows) == files.items()

    # Keep both the directory tree and its lookup table before the file data.
    out = bytearray(dfs[:DFS_ROOT_BYTES])
    relocated = {0: 0}
    for old_entry, (entry_end, *_) in sorted(entries.items()):
        relocated[old_entry] = len(out)
        out.extend(dfs[old_entry:entry_end])
    new_lookup = len(out)
    out.extend(dfs[lookup:])
    struct.pack_into(">I", out, 8, new_lookup)
    struct.pack_into(">I", out, new_lookup + 4, new_lookup + names - lookup)
    assert len(out) <= start

    def padding(offset):
        # Keep each file's PI DMA alignment relative to the DragonFS base.
        return (offset - len(out)) % 16

    def place_file(offset, size):
        out.extend(bytes(padding(offset)))
        relocated[offset] = len(out)
        out.extend(dfs[offset : offset + size])

    ordered = sorted(files.items())
    cursor = len(out)
    prefix = len(ordered)
    for index, (offset, size) in enumerate(ordered):
        cursor += (offset - cursor) % 16 + size
        if cursor > start:
            # Include nearby files already before the window so a large
            # candidate cannot leave a gap the smaller files cannot fill.
            prefix = max(0, index - 16)
            break
    for offset, size in ordered[:prefix]:
        place_file(offset, size)
    remaining = ordered[prefix:]
    chosen = files_before_log(remaining, len(out), start)
    for offset, size in remaining:
        if offset in chosen:
            place_file(offset, size)
    if any(offset not in relocated for offset, _ in remaining):
        out.extend(bytes(end - len(out)))
    for offset, size in remaining:
        if offset not in relocated:
            place_file(offset, size)

    for offset, (_, next_entry, flags, pointer) in entries.items():
        struct.pack_into(
            ">III", out, relocated[offset], relocated[next_entry], flags, relocated[pointer]
        )
    for index, (offset, size) in enumerate(lookup_rows):
        new_offset = relocated[offset]
        assert new_offset + size <= start or new_offset >= end
        assert dfs[offset : offset + size] == out[new_offset : new_offset + size]
        struct.pack_into(">I", out, new_lookup + 16 + 16 * index, new_offset)
    return out


def pack(args):
    archive = args.dfs.read_bytes()
    if archive[12 : 12 + len(DFS_ID)] != DFS_ID:
        raise ValueError("Invalid or incomplete DragonFS archive")
    program = args.elf.with_suffix(".elf.stripped")
    boundary = args.header_flags.index("--save-flags")
    header_flags = args.header_flags[:boundary]
    save_flags = args.header_flags[boundary + 1 :]
    with TemporaryDirectory(dir=args.output.parent) as work:
        work = Path(work)
        symbols = work / args.elf.with_suffix(".elf.sym").name
        # Keep function symbols on cart and full line data in the build ELF.
        subprocess.run([args.sdk / "n64sym", args.elf, symbols], check=True)

        def link(output, dfs):
            parts = [program] + ([] if args.no_symbols else [symbols]) + [dfs]
            subprocess.run(
                [
                    args.sdk / "n64tool",
                    *header_flags,
                    "--output",
                    output,
                    "--align",
                    "256",
                    *parts,
                    *args.extra,
                ],
                check=True,
            )

        rom = work / args.output.name

        def link_menu_layout():
            link(rom, args.dfs)
            base = rom.read_bytes().find(archive)
            if base < 0:
                raise ValueError("DragonFS archive missing from game ROM")
            if base + len(archive) > MENU_LOG_START:
                reserved = reserve_log_page(archive, MENU_LOG_START - base, MENU_LOG_END - base)
                dfs = work / args.dfs.name
                dfs.write_bytes(reserved)
                # Release the first link before n64tool creates its temporary image.
                rom.unlink()
                link(rom, dfs)
                if rom.read_bytes().find(reserved) != base:
                    raise ValueError(
                        "DragonFS offset changed while reserving the SummerCart log page"
                    )

        link_menu_layout()
        if rom.stat().st_size > MENU_ROM_LIMIT:
            # Keep function symbols on cart and inline details in the build ELF.
            print("Packing game ROM without inline debug symbols to fit the SummerCart menu.")
            rom.unlink()
            subprocess.run([args.sdk / "n64sym", "--no-inlines", args.elf, symbols], check=True)
            link_menu_layout()
        if save_flags:
            subprocess.run([args.sdk / "ed64romconfig", *save_flags, rom], check=True)
        if args.everdrive_v25:
            # OS 2.13 selects EEPROM 16K through Q7=2 in ED64/save_db.txt.
            with rom.open("r+b") as image:
                image.seek(0x3C)
                if image.read(4) != b"ED\x00\x2e":
                    raise ValueError("Unexpected KI ROM header for EverDrive 64 v2.5")
                image.seek(0x3C)
                image.write(b"Q7E\x00")
        final = rom.read_bytes()
        if len(final) > MENU_ROM_LIMIT:
            raise ValueError(
                f"game ROM is {len(final)} bytes. The SummerCart menu limit is {MENU_ROM_LIMIT} bytes."
            )
        if any(final[MENU_LOG_START:MENU_LOG_END]):
            raise ValueError("game ROM overlaps the SummerCart menu log page")
        rom.replace(args.output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("elf", type=Path)
    parser.add_argument("dfs", type=Path)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("--everdrive-v25", action="store_true")
    parser.add_argument("--extra", action="append", default=[])
    parser.add_argument(
        "--no-symbols",
        action="store_true",
        help="leave the crash screen's function names in the build ELF only",
    )
    parser.add_argument("--header-flags", nargs=argparse.REMAINDER, required=True)
    pack(parser.parse_args())
