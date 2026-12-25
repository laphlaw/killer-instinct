"""The 8 MiB RAM snapshots the asset tools read, and the ones they accept.

build_ram_snapshots.py builds the snapshots from the ROM and disk image into
build/arcade/ram, from the disk image that setup.py extracts to
build/arcade/kinst.raw. The tools also accept the snapshots captured by hand in MAME
that these replace, and give the same output from either: they zero what the
game wrote while it ran.
"""

import hashlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DISK = ROOT / "build/arcade/kinst.raw"
SNAPSHOTS = ROOT / "build/arcade/ram"
MAIN = SNAPSHOTS / "main.bin"
SELECTION = SNAPSHOTS / "selection.bin"
SIZE = 0x800000

MAIN_SHA256 = {
    "a5c7a77198214f02e4944a03624d63a8cf86adcf7b889d8ffdb2a511bb068b2e": "built",
    "0d137be6a386700f1c18391814457bf7aa31dae89a344991a753f861377c61c9": "captured",
}
SELECTION_SHA256 = {
    "18aa0dedb5b7fe9cbada5e632ac4fb3dbbb64057001c1531e5cb32ba6376f234": "built",
    "4aa1902c2330c46658fcd9179f75de4b0f3c736525ac2728b24f49052b24fc87": "captured",
}


def check(data, accepted, name):
    """Return the SHA-256 of a snapshot, or raise ValueError if it is not accepted."""
    digest = hashlib.sha256(data).hexdigest()
    if len(data) != SIZE or digest not in accepted:
        raise ValueError(
            f"Not a v1.5d {name} RAM snapshot (SHA-256 {digest}). Build it with gmake arcade-ram."
        )
    return digest


def check_main(data):
    return check(data, MAIN_SHA256, "main")


def check_selection(data):
    return check(data, SELECTION_SHA256, "selection")
