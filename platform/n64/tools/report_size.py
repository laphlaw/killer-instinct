#!/usr/bin/env python3
"""Report ROM, program and boot heap sizes against the recorded baseline.

Growth only warns. The check fails when the ROM no longer fits below the
SummerCart menu, or when the heap left at boot falls below BOOT_HEAP_FLOOR.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from n64_sdk import N64_GCCPREFIX

sys.path.insert(0, str(Path(__file__).resolve().parent / "packaging"))
from pack_game_rom import MENU_ROM_LIMIT

BASELINE = Path(__file__).resolve().parents[1] / "tests/performance/size-baseline.json"
# Stage loads take up to 20,552 bytes of the heap left at boot (stages 3, 10,
# 12 and 15 in Ares, December 2026). The rest leaves 8 KiB for the fight's
# own allocations. A game booting with less may run out of memory on a stage.
BOOT_HEAP_FLOOR = 28 * 1024
# The sign says which direction is worse.
MEASURES = {
    "rom_bytes": ("ROM file", 1),
    "program_bytes": ("Program (text, data, bss)", 1),
    "boot_heap_free": ("Heap free at boot, in Ares", -1),
}


def program_sizes(elf):
    tool = N64_GCCPREFIX / "bin/mips64-elf-size"
    fields = (
        subprocess.run([tool, "--format=GNU", elf], capture_output=True, text=True, check=True)
        .stdout.splitlines()[1]
        .split()
    )
    return dict(zip(("text", "data", "bss"), map(int, fields[:3])))


def boot_heap(rom, executable):
    from ares import Ares

    # Saved options can change what the game allocates, so boot without any.
    with TemporaryDirectory() as saves:
        os.environ["ARES_SAVE_DIR"] = saves
        emulator = Ares(str(rom), f"size-{os.getpid()}", executable=executable, run_for_ms=120000)
        try:
            return int(emulator.wait("READY ", timeout=110)["heap_free"])
        finally:
            emulator.close()


def compare(sizes, baseline):
    rows = []
    for key, (label, worse) in MEASURES.items():
        delta = sizes[key] - baseline[key]
        rows.append(
            dict(
                key=key,
                label=label,
                value=sizes[key],
                baseline=baseline[key],
                delta=delta,
                grew=delta * worse > 0,
            )
        )
    return rows


def limits(sizes):
    """The hard limits the sizes break, as messages."""
    broken = []
    if sizes["rom_bytes"] > MENU_ROM_LIMIT:
        broken.append(
            f"the ROM is {sizes['rom_bytes'] - MENU_ROM_LIMIT:,} bytes past the SummerCart menu"
        )
    if sizes["boot_heap_free"] < BOOT_HEAP_FLOOR:
        broken.append(
            f"the heap left at boot is {BOOT_HEAP_FLOOR - sizes['boot_heap_free']:,} bytes"
            f" below the {BOOT_HEAP_FLOOR:,}-byte floor"
        )
    return broken


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--elf", type=Path, help="Default: the ELF next to the ROM")
    parser.add_argument("--baseline", type=Path, default=BASELINE)
    parser.add_argument("--ares")
    parser.add_argument("--report", type=Path)
    parser.add_argument(
        "--accept",
        metavar="REASON",
        help="Allow a boot heap below the floor and record why in the report",
    )
    parser.add_argument(
        "--record", metavar="REASON", help="Write the baseline and record why it changed"
    )
    args = parser.parse_args()
    for reason in (args.accept, args.record):
        if reason is not None and not reason.strip():
            parser.error("Give a written reason")
    rom = args.rom.resolve()
    program = program_sizes(args.elf or rom.with_suffix(".elf"))
    sizes = dict(
        rom_sha256=hashlib.sha256(rom.read_bytes()).hexdigest(),
        rom_bytes=rom.stat().st_size,
        rom_limit=MENU_ROM_LIMIT,
        program=program,
        program_bytes=sum(program.values()),
        boot_heap_free=boot_heap(rom, args.ares),
    )
    baseline = json.loads(args.baseline.read_text()) if args.baseline.is_file() else None
    if baseline is None and not args.record:
        parser.error(f"No size baseline in {args.baseline}")
    rows = compare(sizes, baseline or sizes)
    print(f"{'':28}{'now':>12}{'baseline':>12}{'change':>10}")
    for row in rows:
        print(
            f"{row['label']:28}{row['value']:12,}{row['baseline']:12,}{row['delta']:+10,}"
            + ("  worse" if row["grew"] else "")
        )
    print(f"ROM room below the SummerCart menu: {MENU_ROM_LIMIT - sizes['rom_bytes']:,} bytes")
    print(f"Heap room above the boot floor: {sizes['boot_heap_free'] - BOOT_HEAP_FLOOR:,} bytes")
    grew = [row["label"] for row in rows if row["grew"]]
    broken = limits(sizes)
    if args.report:
        args.report.write_text(
            json.dumps(dict(sizes, comparison=rows, limits=broken, accepted=args.accept), indent=2)
            + "\n"
        )
    if grew:
        print("Warning: larger than the baseline: " + "; ".join(grew) + ".", file=sys.stderr)
    if sizes["rom_bytes"] > MENU_ROM_LIMIT:
        print(f"Failed: {broken[0]}. It cannot load from the SummerCart.", file=sys.stderr)
        return 1
    if broken and not args.accept:
        print(
            f"Failed: {broken[0]}. Free memory, or set N64_SIZE_ACCEPT to a written reason.",
            file=sys.stderr,
        )
        return 1
    if broken:
        print(f"Below the floor, accepted: {args.accept}")
    if args.record:
        args.baseline.write_text(json.dumps(dict(reason=args.record, **sizes), indent=2) + "\n")
        print(f"Recorded {args.baseline}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
