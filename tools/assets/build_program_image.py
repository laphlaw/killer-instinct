#!/usr/bin/env python3
"""Rebuild the arcade program image from the user's v1.5d boot ROM.

The arcade program and its data tables are stored compressed in the boot ROM
(ki-l15d.u98). At power-on, a stub in the ROM decompresses them into RAM at
0x88000000 and jumps there. This tool runs that stub (see boot_stub.py) and
writes the RAM it filled, 0x88000000 to 0x880849F4, as the program image the
RAM snapshots are built from.

The ROM is checked by hash first, and the image after. Both must match
Killer Instinct v1.5d.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import boot_stub

ROOT = Path(__file__).resolve().parents[2]
ROM_NAME = "ki-l15d.u98"
ROM_SIZE = 0x80000
ROM_SHA1 = "607394d4ba1713f38c2cb5159303cace9cde991e"
# Other boot ROMs of the same board, as MAME names them, so a wrong one can
# be named in the error.
OTHER_ROMS = {
    "07254f20707377f7195e64675eb6458e663c1a9a": "Killer Instinct v1.4 (ki-l14.u98)",
    "7f21620a512549db6821a0b4fa53681a767b7974": "Killer Instinct v1.3 (ki-l13.u98)",
    "501e69b3026394f69229a6e9866c1037502b86bb": "Killer Instinct prototype v4.7 (ki-p47.u98)",
    "f5f12311aae922d12f98d72ac8fdd77b7b084af2": "Killer Instinct v1.5d AnyIDE (ki_l15di.u98)",
    "aa7a2a9d72a47dd0ea2ee7b2776b79288060b179": "Killer Instinct 2 v1.4 (ki2-l14.u98)",
    "771d150fb4de0a2ceb279954b9545458e93e2405": "Killer Instinct 2 v1.3 (ki2-l13.u98)",
    "fe447f4b1d29b524f57c5ba1890652ef6afff88a": "Killer Instinct 2 v1.1 (ki2-l11.u98)",
    "756629cd1b51ae50f2b9818765dd3d277c3019b3": "Killer Instinct 2 v1.0 (ki2-l10.u98)",
    "85a009638f2eada4c63240fc30a9e7be59afab7f": "Killer Instinct 2 v1.4 AnyIDE (ki2_l14p.u98)",
    "926dce4bb9016331ea40d3c337a9ace896f07493": "Killer Instinct 2 v1.4k upgrade kit (ki2-l14k.u98)",
    "c28416f94453fd1f73ba01025276a04610569d12": "Killer Instinct 2 v1.3k upgrade kit (ki2-l13k.u98)",
    "1a3b000fdc35b3824a0c8142ba9b496490894543": (
        "Killer Instinct 2 v1.4k upgrade kit AnyIDE (ki2_d14p.u98)"
    ),
}

PROGRAM_START = 0x88000000
PROGRAM_END = 0x880849F4
PROGRAM_SHA256 = "c9448379e557e533611b0e0f7922114b4f7eebb5fa5b1a43887372e443309733"


class InputError(ValueError):
    """The ROM folder does not hold the boot ROM this tool needs."""


def describe(data):
    sha1 = hashlib.sha1(data).hexdigest()
    if sha1 == ROM_SHA1:
        return "Killer Instinct v1.5d"
    return OTHER_ROMS.get(sha1, f"an unknown file (SHA-1 {sha1})")


def read_rom(path):
    """Return the bytes of a v1.5d boot ROM, or raise InputError saying what it is."""
    data = path.read_bytes()
    if len(data) == ROM_SIZE and hashlib.sha1(data).hexdigest() == ROM_SHA1:
        return data
    raise InputError(
        f"{path} is {describe(data)}, not the Killer Instinct v1.5d boot ROM "
        f"{ROM_NAME} (SHA-1 {ROM_SHA1}). This port needs v1.5d."
    )


def find_rom(rom_dir):
    """Find the v1.5d boot ROM in a MAME kinst folder."""
    path = rom_dir / ROM_NAME
    if path.is_file():
        return path
    others = sorted(p for p in rom_dir.glob("*.u98") if p.is_file())
    found = "; ".join(f"{p.name} is {describe(p.read_bytes())}" for p in others)
    raise InputError(
        f"{rom_dir} has no {ROM_NAME}, the Killer Instinct v1.5d boot ROM. "
        + (f"Found instead: {found}. " if found else "")
        + "This port needs v1.5d."
    )


def program_image(rom):
    """Run the boot stub of a v1.5d ROM and return the program image it writes."""
    result = boot_stub.run(rom)
    if result.exit_address != PROGRAM_START:
        raise boot_stub.StubError(
            f"the boot stub jumped to {result.exit_address:#x}, not to {PROGRAM_START:#x}"
        )
    image = bytes(result.main_ram[: PROGRAM_END - PROGRAM_START])
    digest = hashlib.sha256(image).hexdigest()
    if digest != PROGRAM_SHA256:
        raise boot_stub.StubError(
            f"the program image has SHA-256 {digest}, not {PROGRAM_SHA256}. "
            "The ROM matched, so the boot stub runner is at fault."
        )
    return image


def write_atomically(path, data):
    """Replace path with data, never leaving a partial file behind.

    An identical file is left untouched, so make does not rebuild what reads it.
    """
    if path.is_file() and path.read_bytes() == data:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    umask = os.umask(0)
    os.umask(umask)
    with tempfile.NamedTemporaryFile(dir=path.parent, prefix=f".{path.name}.", delete=False) as f:
        try:
            f.write(data)
            f.close()
            # NamedTemporaryFile creates the file readable by its owner only.
            os.chmod(f.name, 0o666 & ~umask)
            os.replace(f.name, path)
        except BaseException:
            os.unlink(f.name)
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group()
    source.add_argument(
        "--rom-dir", type=Path, help=f"MAME kinst folder holding {ROM_NAME} (or ARCADE_ROM_DIR)"
    )
    source.add_argument("--rom", type=Path, help=f"Path of {ROM_NAME} itself")
    parser.add_argument(
        "--output", type=Path, default=ROOT / "build/arcade/program.bin", help="Image to write"
    )
    args = parser.parse_args()
    if args.rom is None:
        from arcade_inputs import require_directory

        rom_dir = require_directory(parser, args.rom_dir, "--rom-dir", "ARCADE_ROM_DIR")
    try:
        path = args.rom or find_rom(rom_dir)
        rom = read_rom(path)
    except (InputError, OSError) as error:
        parser.exit(2, f"{parser.prog}: error: {error}\n")
    started = time.monotonic()
    try:
        image = program_image(rom)
    except boot_stub.StubError as error:
        parser.exit(1, f"{parser.prog}: error: {error}\n")
    write_atomically(args.output, image)
    print(
        json.dumps(
            dict(
                output=str(args.output),
                bytes=len(image),
                sha256=PROGRAM_SHA256,
                seconds=round(time.monotonic() - started, 1),
            )
        )
    )


if __name__ == "__main__":
    main()
