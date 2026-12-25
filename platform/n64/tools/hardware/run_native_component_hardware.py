#!/usr/bin/env python3
"""Capture a qualified native component through the standard guarded SC64 reload."""

import argparse
import json
import subprocess
import time
from pathlib import Path

import sys

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from verify.workspace import file_identity as ident
from hardware.run_audio_combo_hardware import normalize, stop_debug
from hardware.cartridge_lock import CartridgeLock
from hardware.sc64_aux import exchange, resolve_aux_port
from hardware.sc64_config import add_connection_arguments
from hardware.upload_summercart import validate


def execute(args):
    prepared = args.prepared.resolve()
    out = args.output.resolve()
    rom = prepared / "check.z64"
    meta = json.loads((prepared / "build.json").read_text())
    assert 0 < args.timeout <= 600 and args.complete_prefix.endswith(" ")
    assert meta["terminal_reload_only"] is True
    sha = validate(rom, args.ares_acceptance.resolve(), args.expected_sha256)
    assert ident(rom) == meta["ROM"]
    pins = {**meta["pins"], **meta["generated_pins"]}
    for p, v in pins.items():
        assert ident(Path(p)) == v, p
    aux = resolve_aux_port(args.port, args.aux_port)
    out.mkdir(parents=True, exist_ok=False)
    report = dict(
        passed=False,
        capture_only=True,
        physical_hardware=True,
        Ares_only=False,
        ROM=ident(rom),
        sha256=sha,
        preflight=[],
        write_attempted=False,
        rom_written=False,
        boot_acknowledged=False,
        completion_prefix=args.complete_prefix,
        source_pins=pins,
        evidence={
            str(p): ident(p)
            for p in [
                prepared / "build.json",
                args.ares_acceptance.resolve(),
                Path(__file__).resolve(),
            ]
        },
        limits="Guarded physical native capture only. Functional and cost acceptance require the component-specific checker; no gameplay, audio or FPS qualification.",
    )

    def save():
        (out / "capture.json").write_text(json.dumps(report, indent=2) + "\n")

    save()
    process = None
    try:
        for command in ("ping", "halt"):
            reply = exchange(aux, command, 10)
            report["preflight"].append(reply)
            save()
            assert reply.get("acknowledged"), command + " lacked ACK; no ROM write attempted"
        assert ident(rom) == meta["ROM"]
        upload = [
            str(args.deployer),
            "-p",
            args.port,
            "upload",
            "--reboot",
            "--save-type",
            "eeprom16k",
            str(rom),
        ]
        debug = [str(args.deployer), "-p", args.port, "debug", "--no-writeback"]
        report.update(commands=[upload, debug], write_attempted=True)
        save()
        with (out / "upload.log").open("w") as u, (out / "console.log").open("w") as c:
            subprocess.run(upload, stdout=u, stderr=subprocess.STDOUT, check=True)
            report["rom_written"] = True
            process = subprocess.Popen(
                debug, stdin=subprocess.PIPE, stdout=c, stderr=subprocess.STDOUT
            )
            report["debug_pid"] = process.pid
            save()
            deadline = time.monotonic() + args.timeout
            while True:
                text = (out / "console.log").read_text(errors="replace")
                assert not any(
                    t in text for t in ("ASSERTION FAILED:", "CPU EXCEPTION", "freezeUnmapped")
                ), "Native component failure"
                complete = text[: text.rfind("\n") + 1]
                if any(
                    l.startswith(args.complete_prefix) for l in normalize(complete).splitlines()
                ):
                    break
                assert process.poll() is None, "Debugger exited before completion"
                if time.monotonic() >= deadline:
                    raise TimeoutError("No component completion before deadline")
                time.sleep(0.1)
            stop_debug(process)
            report["debug_exit_code"] = process.returncode
            process = None
        report["boot_ping"] = exchange(aux, "ping", 10)
        report["boot_acknowledged"] = bool(report["boot_ping"].get("acknowledged"))
        assert report["boot_acknowledged"], "Terminal capture but no fresh reload ACK"
        (out / "native.log").write_text(
            normalize((out / "console.log").read_text(errors="replace"))
        )
        for p, v in pins.items():
            assert ident(Path(p)) == v, p
        assert ident(rom) == meta["ROM"]
        report["passed"] = True
    except Exception as error:
        report["error"] = repr(error)
        raise
    finally:
        if process is not None:
            stop_debug(process)
        for name in ("upload.log", "console.log", "native.log"):
            p = out / name
            if p.exists():
                report["evidence"][str(p)] = ident(p)
        save()
    return report


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("prepared", "output", "ares-acceptance"):
        p.add_argument("--" + name, type=Path, required=True)
    p.add_argument("--expected-sha256", required=True)
    p.add_argument("--complete-prefix", required=True)
    p.add_argument("--timeout", type=float, default=300)
    add_connection_arguments(p, aux=True)
    arguments = p.parse_args()
    with CartridgeLock(arguments.port, "native component capture"):
        result = execute(arguments)
    print(
        json.dumps({k: result[k] for k in ("passed", "ROM", "capture_only", "boot_acknowledged")})
    )
