#!/usr/bin/env python3
"""Upload an Ares-qualified ROM through the running game's guarded SC64 reload.

No cold/crashed-console bypass. --dry-run validates files without touching USB.
"""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from hardware.cartridge_lock import CartridgeLock
from hardware.sc64_aux import exchange, resolve_aux_port
from hardware.sc64_config import add_connection_arguments

ROOT = Path(__file__).resolve().parents[4]


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1048576), b""):
            h.update(block)
    return h.hexdigest()


def validate(rom, gate_path, expected=None):
    gate = json.loads(gate_path.read_text())
    sha = digest(rom)
    if gate.get("passed") is not True or not (
        gate.get("Ares_only") is True or gate.get("physical_hardware") is False
    ):
        raise ValueError("A passing explicitly scoped Ares receipt is required")
    if gate.get("sha256") != sha or (expected and expected != sha):
        raise ValueError("ROM SHA256 does not match qualification/expected hash")
    if not 0 < rom.stat().st_size <= 0x03FF0000:
        raise ValueError("ROM overlaps the reserved USB reload scratch area")
    return sha


def execute(a, exchange_fn=exchange, run_fn=subprocess.run):
    rom = a.rom.resolve()
    sha = validate(rom, a.ares_acceptance, a.expected_sha256)
    receipt = {
        "rom": str(rom),
        "sha256": sha,
        "ares_acceptance": str(a.ares_acceptance.resolve()),
        "write_attempted": False,
        "rom_written": False,
        "boot_acknowledged": False,
        "passed": False,
        "preflight": [],
        "boot_pings": [],
        "limits": "Upload/boot ACK only; not physical image, sound or performance acceptance.",
    }
    if a.dry_run:
        return dict(receipt, dry_run=True, files_validated=True)
    if not a.port:
        raise ValueError("Supply --port or configure SC64_PORT for a live upload")
    if not a.deployer.is_file():
        raise ValueError("Supply an installed official sc64deployer with --deployer")
    aux = resolve_aux_port(a.port, a.aux_port)
    with CartridgeLock(a.port, "guarded upload") as lock:
        return upload(a, rom, sha, aux, receipt, exchange_fn, run_fn, lock.fds)


def upload(a, rom, sha, aux, receipt, exchange_fn, run_fn, fds):
    a.output.mkdir(parents=True, exist_ok=False)

    def save():
        (a.output / "acceptance.json").write_text(json.dumps(receipt, indent=2) + "\n")

    try:
        for command in ("ping", "halt"):
            result = exchange_fn(aux, command, 10)
            receipt["preflight"].append(result)
            save()
            if not result.get("acknowledged"):
                raise RuntimeError(command + " lacked N64 ACK; no ROM write attempted")
        if digest(rom) != sha:
            raise RuntimeError("ROM changed during preflight; no ROM write attempted")
        argv = [str(a.deployer), "-p", a.port, "upload", "--reboot", "--save-type", "eeprom16k"]
        argv.append(str(rom))
        receipt["command"] = argv
        receipt["write_attempted"] = True
        save()
        with (a.output / "upload.log").open("w") as log:
            run_fn(argv, stdout=log, stderr=subprocess.STDOUT, check=True, pass_fds=fds)
        receipt["rom_written"] = True
        save()
        for _ in range(3):
            result = exchange_fn(aux, "ping", 10)
            receipt["boot_pings"].append(result)
            save()
            if result.get("acknowledged"):
                receipt["boot_acknowledged"] = True
                break
        if not receipt["boot_acknowledged"]:
            raise RuntimeError("ROM written but fresh boot ACK absent; do not blindly re-upload")
        if digest(rom) != sha:
            raise RuntimeError("ROM file changed after upload")
        receipt["passed"] = True
        save()
        return receipt
    except Exception as error:
        receipt["error"] = str(error)
        receipt["recovery"] = (
            "A failed handoff/upload can leave the console halted. Inspect receipt; physical reset may be needed. No automatic retry or firmware reset."
        )
        save()
        raise


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--rom", type=Path, required=True)
    p.add_argument("--ares-acceptance", type=Path, required=True)
    p.add_argument("--expected-sha256")
    add_connection_arguments(p, aux=True, port_required=False)
    p.add_argument("--output", type=Path, default=ROOT / "build/n64/sc64-upload")
    p.add_argument("--dry-run", action="store_true")
    return p


if __name__ == "__main__":
    args = parser().parse_args()
    try:
        print(json.dumps(execute(args), indent=2))
    except Exception as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
