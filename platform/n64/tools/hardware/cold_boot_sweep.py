#!/usr/bin/env python3
"""Run Ares-qualified fight diagnostics on one console, with a cold boot for each.

    cold_boot_sweep.py --output DIR FOLDER [FOLDER ...]

Each folder comes from explore_fight_performance.py build and ares. Its ROM is
loaded into cartridge memory over USB with the console off. Full bouts also
append diagnostic telemetry to SD. The cartridge is reset after the sweep, its
startup settings and installed ROM are verified, and the original power state
is restored.
"""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import explore_fight_performance as explorer
from diagnostics.read_summercart_crash import read_crash
from hardware.cartridge_lock import CartridgeLock
from hardware.console_power import ConsolePower, PowerError
from hardware.run_audio_combo_hardware import normalize, stop_debug
from hardware.sc64_config import add_connection_arguments
from hardware.update_summercart_startup import STARTUP
from hardware.upload_summercart import digest, validate

QUIET_SECONDS = 60
RUN_SECONDS = 500
FULL_BOUT_SECONDS = 240
CRASH_TEXT = ("ASSERTION FAILED", "CPU EXCEPTION", "RDPQ VALIDATION ERROR")
# `sc64deployer info` lines that change by themselves or when the menu boots.
VOLATILE = (
    "RTC",
    "PI I/O",
    "CIC step",
    "Diagnostic data",
    "Button state",
    "Bootloader switch",
    "ROM write",
    "SD card status",
)


def cart_settings(info):
    return [
        line.strip() for line in info.splitlines() if not any(word in line for word in VOLATILE)
    ]


def read_info(args):
    return subprocess.run(
        [args.deployer, "-p", args.port, "info"],
        check=True,
        capture_output=True,
        text=True,
        timeout=20,
    ).stdout


def capture(args, raw, quiet_seconds, run_seconds):
    """Collect USB text until the diagnostic finishes. Returns an error or None."""
    started = quiet_since = time.monotonic()
    size = 0
    with raw.open("w") as log:
        debug = subprocess.Popen(
            [args.deployer, "-p", args.port, "debug", "--no-writeback"],
            stdin=subprocess.PIPE,
            stdout=log,
            stderr=subprocess.STDOUT,
        )
        try:
            while True:
                text = normalize(raw.read_text(errors="replace"))
                now = time.monotonic()
                if len(text) != size:
                    size, quiet_since = len(text), now
                if any(words in text for words in CRASH_TEXT):
                    return text[-300:]
                if re.search(r"^EXPLORE_DONE cases=\d+\n", text, re.M):
                    return None
                if debug.poll() is not None:
                    return f"USB debug exited with status {debug.returncode}"
                if now - quiet_since > quiet_seconds or now - started > run_seconds:
                    return f"stopped after {size} bytes of output"
                time.sleep(0.5)
        finally:
            stop_debug(debug)


def qualified(source):
    plan = json.loads((source / "plan.json").read_text())
    rom = source / explorer.ROM_NAME
    gate_path = source / "ares-verification.json"
    validate(rom, gate_path, plan["sha256"])
    explorer.cpu_profile_elf(source, plan)
    reference = json.loads((source / "ares-results.json").read_text())
    if plan.get("full_bouts"):
        gate = json.loads(gate_path.read_text())
        if not (
            gate.get("completed") == gate.get("cases") == len(plan["cases"])
            and len(reference["bouts"]) == len(plan["cases"])
            and reference["sha256"] == plan["sha256"]
        ):
            raise ValueError(f"Incomplete Ares full-bout qualification in {source}")
    return rom, plan, reference


def measure(args, power, rom, plan, reference, output):
    output.mkdir()
    full_bouts = plan.get("full_bouts", False)
    quiet_seconds = FULL_BOUT_SECONDS if full_bouts else QUIET_SECONDS
    run_seconds = 45 + FULL_BOUT_SECONDS * len(plan["cases"]) if full_bouts else RUN_SECONDS
    power.off()
    if digest(rom) != plan["sha256"]:
        raise ValueError(f"ROM changed after Ares validation: {rom}")
    with (output / "upload.log").open("w") as log:
        subprocess.run(
            [args.deployer, "-p", args.port, "upload", str(rom)],
            check=True,
            timeout=120,
            stdout=log,
            stderr=subprocess.STDOUT,
        )
    power.on()
    raw = output / "usb.log"
    if error := capture(args, raw, quiet_seconds, args.timeout or run_seconds):
        return error
    normalized = output / "normalized.log"
    normalized.write_text(normalize(raw.read_text(errors="replace")))
    result = explorer.analyze_run(plan, normalized, rom.parent)
    result.update(sha256=plan["sha256"], playable_sha256=plan["playable_sha256"])
    result["ares_state_differences"] = explorer.gameplay_differences(result, reference, full_bouts)
    report = output / "results.json"
    report.write_text(json.dumps(result, indent=2) + "\n")
    if full_bouts:
        result["sd_log"] = explorer.read_full_bout_sd(args, output, result, power, resume=False)
        report.write_text(json.dumps(result, indent=2) + "\n")
    differences = result["ares_state_differences"]
    return f"gameplay differs from Ares in cases {differences}" if differences else None


def snapshot(args, output, label):
    info = read_info(args)
    (output / f"cart-{label}.txt").write_text(info)
    config = output / f"menu-{label}.ini"
    with tempfile.TemporaryDirectory(dir=output) as work:
        rom = Path(work) / "installed.z64"
        for remote, local in (("/menu/config.ini", config), (STARTUP, rom)):
            subprocess.run(
                [args.deployer, "-p", args.port, "sd", "download", remote, str(local)],
                check=True,
                timeout=150,
            )
        return dict(settings=cart_settings(info), config=digest(config), installed=digest(rom))


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("folders", nargs="+", type=Path)
    parser.add_argument("--output", type=Path, required=True, help="Fresh output directory")
    parser.add_argument("--timeout", type=float, help="Maximum seconds per diagnostic ROM")
    add_connection_arguments(parser)
    args = parser.parse_args()
    if args.timeout is not None and not 0 < args.timeout < float("inf"):
        parser.error("--timeout must be positive and finite")
    jobs = [qualified(folder.resolve()) for folder in args.folders]
    args.deployer, output = str(args.deployer), args.output.resolve()
    output.mkdir(parents=True)
    power = ConsolePower(args.deployer, args.port)
    failed = 0
    with CartridgeLock(args.port, "cold boot sweep"):
        initial = power.state()
        if initial is None:
            raise RuntimeError("Could not confirm the console's initial power state")
        receipt = dict(port=args.port, initial_power=initial, power=power.log, passed=False)
        before = None
        try:
            power.off()
            before = receipt["before"] = snapshot(args, output, "before")
            for number, (rom, plan, reference) in enumerate(jobs):
                name = f"{number:02}-{rom.parent.parent.name}-{rom.parent.name}"
                print(f"{name}: starting", flush=True)
                error = measure(args, power, rom, plan, reference, output / name)
                print(f"{name}: {error or 'passed'}", flush=True)
                if error:
                    failed += 1
                    if crash := read_crash(args.deployer, args.port):
                        (output / name / "crash.txt").write_text(crash)
        except PowerError as error:
            receipt["power_error"] = str(error)
            raise
        finally:
            try:
                if before is not None and "power_error" not in receipt:
                    power.off()
                    subprocess.run(
                        [args.deployer, "-p", args.port, "reset"], check=True, timeout=20
                    )
                    time.sleep(1)
                    after = receipt["after"] = snapshot(args, output, "after")
                    changed = [key for key in before if before[key] != after[key]]
                    if changed:
                        raise RuntimeError(
                            f"Console startup snapshot changed: {', '.join(changed)}"
                        )
            except PowerError as error:
                receipt["power_error"] = str(error)
                raise
            finally:
                try:
                    if "power_error" not in receipt:
                        power.set(initial)
                        receipt["final_power"] = power.state()
                        if receipt["final_power"] != initial:
                            raise PowerError(
                                "Could not confirm restoration of the initial power state"
                            )
                        receipt["passed"] = before is not None and before == receipt.get("after")
                except PowerError as error:
                    receipt["power_error"] = str(error)
                    raise
                finally:
                    (output / "restore.json").write_text(json.dumps(receipt, indent=2) + "\n")
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
