#!/usr/bin/env python3
"""Install the verified KI playable ROM as the SummerCart SD startup build."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from diagnostics.read_summercart_crash import read_crash
from hardware.cartridge_lock import CartridgeLock
from hardware.console_power import ConsolePower
from hardware.sc64_aux import exchange, resolve_aux_port
from hardware.sc64_config import add_connection_arguments
from hardware.upload_summercart import ROOT, digest, validate

STARTUP = "/Killer-Instinct.z64"


def update(args, power, output, receipt, fds=()):
    rom = args.rom.resolve()
    gate = args.ares_acceptance or rom.with_name("ares-verification.json")
    sha = validate(rom, gate)
    receipt.update(rom=str(rom), sha256=sha, acceptance=str(gate.resolve()))
    aux = resolve_aux_port(args.port, args.aux_port)
    cart = [str(args.deployer), "-p", args.port, "sd"]
    power.check_shortcuts()
    receipt["power"] = power.log

    crash = read_crash(args.deployer, args.port)
    if crash is not None:
        path = output / "crash-before-update.txt"
        path.write_text(crash + "\n")
        receipt["saved_crash"] = str(path)
        print(f"Saved crash trace to {path}", flush=True)

    def sd(action, *paths):
        with (output / "sd.log").open("a") as log:
            subprocess.run(
                [*cart, action, *map(str, paths)],
                check=True,
                timeout=90,
                stdout=log,
                stderr=subprocess.STDOUT,
                pass_fds=fds,
            )

    # Only remove backups created by a completed update for this same cartridge.
    prior_backups = set()
    removed_backups = set()
    for path in output.parent.glob("*/acceptance.json"):
        try:
            prior = json.loads(path.read_text())
        except (OSError, ValueError):
            continue
        if prior.get("passed") and prior.get("port", args.port) == args.port:
            removed_backups.update(prior.get("removed_backups", ()))
            prior_backup = prior.get("retained_previous")
            if isinstance(prior_backup, str) and re.fullmatch(
                r"/KI-previous-\d{8}T\d{12}Z\.z64", prior_backup
            ):
                prior_backups.add(prior_backup)

    # Keep the existing startup ROM in place until the staging copy is verified.
    suffix = output.name
    staging = f"/KI-update-{suffix}.z64"
    previous = f"/KI-previous-{suffix}.z64"
    receipt.update(staging=staging, previous=previous)
    with tempfile.TemporaryDirectory(dir=output) as temporary:
        working = Path(temporary)
        snapshot = working / "ki-perf.z64"
        shutil.copyfile(rom, snapshot)
        if digest(snapshot) != sha:
            raise RuntimeError("ROM changed after validation")
        print("Turning off the N64", flush=True)
        power.off()
        off_probe = exchange(aux, "ping", 2)
        receipt["off_probe"] = off_probe
        if not off_probe["SC64_command_accepted"] or off_probe["acknowledged"]:
            raise RuntimeError("Unexpected console response after the Home power-off action")
        print("Copying and verifying the startup ROM on SD", flush=True)
        sd("upload", snapshot, staging)
        readback = working / "readback.z64"
        sd("download", staging, readback)
        if digest(readback) != sha:
            raise RuntimeError("SD readback differs from the verified ROM")
        receipt["readback_verified"] = True

        sd("mv", STARTUP, previous)
        try:
            sd("mv", staging, STARTUP)
        except (OSError, subprocess.SubprocessError) as error:
            try:
                sd("mv", previous, STARTUP)
            except (OSError, subprocess.SubprocessError) as rollback_error:
                raise RuntimeError(
                    f"Could not restore startup file. Previous ROM remains at {previous}"
                ) from rollback_error
            raise error
        receipt["installed"] = True
        receipt["retained_previous"] = previous
        for backup in sorted(prior_backups - removed_backups):
            try:
                sd("rm", backup)
                receipt.setdefault("removed_backups", []).append(backup)
            except (OSError, subprocess.SubprocessError) as error:
                receipt.setdefault("backup_cleanup_errors", {})[backup] = str(error)

    print("Turning on the N64 and checking startup", flush=True)
    power.on()
    pings = receipt["boot_pings"] = []
    for _ in range(3):
        result = exchange(aux, "ping", 10)
        pings.append(result)
        if result["acknowledged"]:
            receipt["boot_acknowledged"] = True
            break
    else:
        raise RuntimeError(f"N64 did not acknowledge startup. Previous ROM retained at {previous}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--rom", type=Path, default=ROOT / "build/backlog-playable/latest/ki-perf.z64"
    )
    parser.add_argument("--ares-acceptance", type=Path)
    parser.add_argument("--output", type=Path, default=ROOT / "build/n64/startup-updates")
    add_connection_arguments(parser, aux=True)
    parser.add_argument("--power-off", help="Shortcut that sets the N64 outlet off")
    parser.add_argument("--power-on", help="Shortcut that sets the N64 outlet on")
    args = parser.parse_args()
    try:
        resolve_aux_port(args.port, args.aux_port)
        power = ConsolePower(args.deployer, args.port, off=args.power_off, on=args.power_on)
        with CartridgeLock(args.port, "startup update") as lock:
            start = time.monotonic()
            output = args.output.resolve() / datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
            output.mkdir(parents=True, exist_ok=False)
            receipt = {"passed": False, "port": args.port}
            try:
                update(args, power, output, receipt, lock.fds)
                receipt["passed"] = True
            except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
                receipt["error"] = str(error)
                raise
            finally:
                receipt["seconds"] = round(time.monotonic() - start, 2)
                (output / "acceptance.json").write_text(json.dumps(receipt, indent=2) + "\n")
                print(f"Update receipt: {output / 'acceptance.json'}", flush=True)
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        return 1
    print(f"SummerCart startup verified in {receipt['seconds']:.1f} seconds.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
