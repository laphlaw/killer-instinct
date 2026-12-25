#!/usr/bin/env python3
"""Capture one qualified normal-menu audio combo through guarded SC64 reload."""

import argparse
import json
from pathlib import Path
import signal
import subprocess
import time

import sys

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from check_audio_combo import validate as validate_combo
from check_cumulative_stack_benchmark import ident, same, rows
from hardware.cartridge_lock import CartridgeLock
from hardware.sc64_aux import exchange, resolve_aux_port
from hardware.sc64_config import add_connection_arguments
from hardware.upload_summercart import validate as validate_upload

FAILURES = ("ASSERTION FAILED:", "CPU EXCEPTION", "AUDIO_GAP ", "AUDIO_MISSING ", "freezeUnmapped")


def normalize(text):
    # Historical physical console logs have standalone '[Debug]: Started' and
    # '[Debug]: Stopped' wrappers. No timestamp/ANSI/other prefix is guessed away.
    return (
        "\n".join(
            line
            for line in text.splitlines()
            if line not in ("[Debug]: Started", "[Debug]: Stopped")
        )
        + "\n"
    )


def stop_debug(process):
    if process.poll() is None:
        process.send_signal(signal.SIGINT)
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=5)


def compare_physical(result, path):
    reference = json.loads(path.read_text())
    assert (
        reference["passed"]
        and reference["physical_hardware"] is True
        and reference["Ares_only"] is False
    )
    for field in (
        "states",
        "game_audio_events",
        "game_sample_delta",
        "automenu",
        "automenu_ready",
        "effective_policy",
    ):
        same(result[field], reference[field], "physical arms " + field)
    for epoch in ("audio_begin", "fixed_tick_audio"):
        for field in ("samples", "events", "pcm_fnv", "source_silent"):
            same(
                result[epoch][field],
                reference[epoch][field],
                "physical arms " + epoch + " " + field,
            )
    return {"path": str(path), **ident(path)}


def bounded_gate(meta, text, result):
    schema = rows(text, "CB_LOG_BUFFER")
    if not meta.get("bounded_logging"):
        return False, schema
    same(len(schema), 1, "bounded-log metadata coverage")
    record = schema[0]
    for key, value in {
        "dropped": "0",
        "completion_render_omitted": "1",
        "terminal_observer": "1",
        "audio_stopped": "1",
        "DAC_complete_claim": "0",
    }.items():
        same(record[key], value, "bounded-log " + key)
    capacity, count, fields, size, payload, used = [
        int(record[k])
        for k in ("capacity", "count", "fields", "record_bytes", "payload_bytes", "used_bytes")
    ]
    assert 0 < count <= capacity and fields > 0
    same(size, fields * 4, "bounded frame word size")
    same(payload, capacity * size, "bounded payload allocation")
    same(used, count * size, "bounded payload used")
    assert int(record["metadata_bytes"]) >= 12
    frames = result["frames"]
    same(count, len(frames), "bounded frame count")
    for key, value in {
        "first_frame": frames[0]["frame"],
        "last_frame": frames[-1]["frame"],
        "last_tick": frames[-1]["tick"],
    }.items():
        same(record[key], value, "bounded " + key)
    stops = rows(text, "CB_DIAGNOSTIC_STOP")
    same(len(stops), 1, "terminal stop coverage")
    for key, value in {
        "tick": "600",
        "generated_epoch_end": "600",
        "audio_stopped": "1",
        "terminal_observer": "1",
        "DAC_complete_claim": "0",
    }.items():
        same(stops[0][key], value, "terminal stop " + key)
    lines = text.splitlines()
    audio600 = [
        i
        for i, line in enumerate(lines)
        if line.startswith("AUDIO ") and rows(line, "AUDIO")[0].get("tick") == "600"
    ]
    assert audio600, "Missing generated audio600 snapshot"
    stop = next(i for i, line in enumerate(lines) if line.startswith("CB_DIAGNOSTIC_STOP "))
    dump = next(i for i, line in enumerate(lines) if line.startswith("CB_LOG_BUFFER "))
    complete = next(i for i, line in enumerate(lines) if line.startswith("CB_COMPLETE "))
    assert max(audio600) < stop < dump < complete, (
        "Generated epoch must finish before stop, dump and completion"
    )
    assert all(i > dump for i, line in enumerate(lines) if line.startswith("CB_FRAME ")), (
        "CB_FRAME streamed during measured epoch"
    )
    return True, schema


def execute(
    args,
    exchange_fn=exchange,
    run_fn=subprocess.run,
    popen_fn=subprocess.Popen,
    combo_fn=validate_combo,
    clock_fn=time.monotonic,
    sleep_fn=time.sleep,
):
    prepared = args.prepared.resolve()
    out = args.output.resolve()
    rom = prepared / "ki-perf.z64"
    assert 0 < args.timeout <= 600, "Timeout must be in (0,600] seconds"
    meta = json.loads((prepared / "build.json").read_text())
    direct = getattr(args, "direct_hardware_reason", None)
    gate = args.ares_acceptance.resolve() if args.ares_acceptance else None
    assert bool(gate) != bool(direct), (
        "Supply either an Ares receipt or an explicit direct-hardware reason"
    )
    if gate:
        sha = validate_upload(rom, gate, args.expected_sha256)
    else:
        assert direct.strip() and args.expected_sha256, (
            "Direct hardware requires a reason and expected ROM hash"
        )
        sha = ident(rom)["sha256"]
        same(sha, args.expected_sha256, "direct hardware expected hash")
        assert 0 < rom.stat().st_size <= 0x03FF0000, "ROM overlaps reserved reload scratch"

    same(ident(rom), meta["ROM"], "prepared ROM identity")
    for path, pin in meta["pins"].items():
        same(ident(Path(path)), pin, "build pin " + path)
    if meta.get("source") is not None:
        same(ident(prepared / "main.c"), meta["source"], "private main source")
    assert args.deployer.is_file(), "Supply the installed official sc64deployer"
    aux = resolve_aux_port(args.port, args.aux_port)
    out.mkdir(parents=True, exist_ok=False)
    (out / "prepared-build.json").write_bytes((prepared / "build.json").read_bytes())
    if gate:
        (out / "ares-gate.json").write_bytes(gate.read_bytes())
    report = {
        "passed": False,
        "physical_hardware": True,
        "Ares_only": False,
        "ROM": ident(rom),
        "sha256": sha,
        "prepared": str(prepared),
        "build": {"path": str(prepared / "build.json"), **ident(prepared / "build.json")},
        "Ares_gate": {"path": str(gate), **ident(gate)} if gate else None,
        "direct_hardware_reason": direct,
        "preflight": [],
        "write_attempted": False,
        "rom_written": False,
        "debug_started": False,
        "boot_acknowledged": False,
        "source_records": {
            str(p): ident(p)
            for p in [
                Path(__file__).resolve(),
                prepared / "main.c",
                *[
                    (Path(__file__).resolve().parents[1] / name).resolve()
                    for name in (
                        "check_audio_combo.py",
                        "analyze_real_combo.py",
                        "upload_summercart.py",
                        "sc64_aux.py",
                        "check_cumulative_stack_benchmark.py",
                    )
                ],
            ]
        },
        "build_pins": meta["pins"],
        "commands": [],
        "performance_credit": False,
        "limits": "One physical input-only normal-menu combo. Generated PCM/state/event gates are not DAC/listening or whole-game acceptance. Frame FPS credit requires bounded-log build metadata and matching runtime log schema.",
    }

    def save():
        (out / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")

    save()
    process = None
    try:
        for message in ("ping", "halt"):
            reply = exchange_fn(aux, message, 10)
            report["preflight"].append(reply)
            save()
            assert reply.get("acknowledged"), message + " lacked N64 ACK; no ROM write attempted"
        same(ident(rom), meta["ROM"], "ROM after preflight")
        for path, pin in meta["pins"].items():
            same(ident(Path(path)), pin, "pre-upload build pin " + path)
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
        report["commands"] = [upload, debug]
        report["write_attempted"] = True
        save()
        # Open capture first; launch the listener immediately after upload. A
        # boot ping here would consume the menu/audio epoch's USB log packets.
        with (
            (out / "console.log").open("w") as console,
            (out / "upload.log").open("w") as upload_log,
        ):
            run_fn(upload, stdout=upload_log, stderr=subprocess.STDOUT, check=True)
            report["rom_written"] = True
            # Deployer debug exits on stdin EOF; keep an owned pipe open until
            # CB_COMPLETE, matching the established physical profiler runner.
            process = popen_fn(
                debug, stdin=subprocess.PIPE, stdout=console, stderr=subprocess.STDOUT
            )
            report.update(rom_written=True, debug_started=True, debug_pid=process.pid)
            save()
            deadline = clock_fn() + args.timeout
            try:
                while True:
                    text = (out / "console.log").read_text(errors="replace")
                    assert not any(message in text for message in FAILURES), (
                        "Native runtime/audio failure during capture"
                    )
                    complete_text = text[: text.rfind("\n") + 1]
                    if rows(normalize(complete_text), "CB_COMPLETE"):
                        break
                    assert process.poll() is None, "USB debugger exited before CB_COMPLETE"
                    if clock_fn() >= deadline:
                        raise TimeoutError("No CB_COMPLETE before physical capture deadline")
                    sleep_fn(0.1)
            finally:
                stop_debug(process)
                report["debug_exit_code"] = process.returncode
                process = None
        # Only after the full epoch is captured and debugger releases the link.
        report["boot_ping"] = exchange_fn(aux, "ping", 10)
        report["boot_acknowledged"] = bool(report["boot_ping"].get("acknowledged"))
        save()
        assert report["boot_acknowledged"], (
            "Captured epoch but fresh post-debug N64 ping lacked ACK"
        )
        raw = (out / "console.log").read_text(errors="replace")
        text = normalize(raw)
        assert not any(message in text for message in FAILURES), (
            "Native runtime/audio failure in complete log"
        )
        normalized = out / "game.log"
        normalized.write_text(text)
        result = combo_fn(prepared, normalized, gate)
        # analyze_real_combo historically labels every result Ares-only; this
        # caller is the physical capture owner and must correct that provenance.
        result.update(physical_hardware=True, Ares_only=False)
        result["analyzer_limits"] = result.pop("limits", "")
        bounded = meta.get("bounded_logging")
        performance, schema = bounded_gate(meta, text, result)
        if not performance:
            for summary in result.get("summary", []):
                summary.pop("rendered_FPS", None)
        if args.physical_reference:
            result["physical_reference"] = compare_physical(
                result, args.physical_reference.resolve()
            )
        report.update(result)
        report.update(
            passed=True,
            physical_hardware=True,
            Ares_only=False,
            performance_credit=performance,
            bounded_logging=bounded,
            bounded_log_schema=schema,
            limits="One physical input-only normal-menu combo; "
            + (
                "exact Ares state/events/generated PCM epochs matched. "
                if gate
                else "Ares skipped by explicit request; hardware gameplay/event/duration checks passed. "
            )
            + (
                "Bounded-log frame timings remain instrumented; external DAC/listening and whole-game acceptance are excluded."
                if performance
                else "Frame FPS credit withheld: bounded-log metadata/schema absent. External DAC/listening and whole-game acceptance are excluded."
            ),
        )
        same(ident(rom), meta["ROM"], "ROM after capture")
        for path, pin in meta["pins"].items():
            same(ident(Path(path)), pin, "post-capture build pin " + path)
    except Exception as error:
        report.update(
            passed=False,
            error=repr(error),
            recovery="No automatic upload retry, firmware reset or cold bypass. Inspect captured logs; root owns guarded restoration to playable302.",
        )
        raise
    finally:
        if process is not None:
            stop_debug(process)
        for name in ("console.log", "game.log", "upload.log"):
            path = out / name
            if path.exists():
                report[name] = {"path": str(path), **ident(path)}
        save()
    return report


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("prepared", "output"):
        p.add_argument("--" + key, type=Path, required=True)
    qualification = p.add_mutually_exclusive_group(required=True)
    qualification.add_argument("--ares-acceptance", type=Path)
    qualification.add_argument("--direct-hardware-reason")
    p.add_argument("--physical-reference", type=Path)
    p.add_argument("--expected-sha256")
    add_connection_arguments(p, aux=True)
    p.add_argument("--timeout", type=float, default=120)
    return p


if __name__ == "__main__":
    arguments = parser().parse_args()
    with CartridgeLock(arguments.port, "audio combo capture"):
        result = execute(arguments)
    print(
        json.dumps(
            {
                k: result[k]
                for k in (
                    "passed",
                    "ROM",
                    "boot_acknowledged",
                    "physical_hardware",
                    "Ares_only",
                    "performance_credit",
                )
            },
            indent=2,
        )
    )
