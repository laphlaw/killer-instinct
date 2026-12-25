#!/usr/bin/env python3
"""Exercise the cartridge ladder, versus clips, and Options reset without a controller."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import signal
import struct
import subprocess
import sys
import time

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from ares import Ares, DEFAULT_ARES, ROOT
from hardware.cartridge_lock import CartridgeLock
from hardware.sc64_config import add_connection_arguments
from hardware.upload_summercart import validate


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def prepare(parent, out, usb_trace):
    out.mkdir(parents=True)
    for suffix in (
        "*.o",
        "*.d",
        "build-config.txt",
        ".playable-assets",
        "cart64-fmv.dfs",
        "cartridge_cinematics.h",
    ):
        for path in parent.glob(suffix):
            shutil.copy2(path, out)
    shutil.copytree(parent / "opening-root", out / "opening-root")
    shutil.copy2(parent / "opening-root.ready", out)
    # The game ROM's boot symbols refer to the same opening DSOs.
    shutil.copytree(parent / "opening-obj", out / "opening-obj")
    shutil.copytree(parent / "opening-t3d", out / "opening-t3d")
    playable = ROOT / "platform/n64"
    # Every other object comes from the parent, which must share its configuration.
    (out / "Makefile").write_text(
        "\n".join(
            (
                f"SESSION_HOOKS := {playable}/tests/runtime/versus-script",
                f"PLAYABLE_PARENT := {parent}",
                f"include {playable}/mk/playable.mk",
                *(["main.o: LOCAL_FLAGS += -DKI_N64_CART_USB_TRACE=1"] if usb_trace else []),
            )
        )
        + "\n"
    )
    with (out / "build.log").open("w") as log:
        subprocess.run(
            [
                "gmake",
                "-j",
                "6",
                "-o",
                "cart64-fmv.dfs",
                "-o",
                "cartridge_cinematics.h",
                "-o",
                "opening-root.ready",
                "-W",
                str(playable / "src/runtime/main.c"),
            ],
            cwd=out,
            check=True,
            stdout=log,
            stderr=subprocess.STDOUT,
        )
    assert digest(out / "cart64-fmv.dfs") == digest(parent / "cart64-fmv.dfs")
    return out / "Killer-Instinct.z64"


def check(log):
    def rows(prefix):
        return [line for line in log.splitlines() if line.startswith(prefix)]

    assert "ASSERTION FAILED:" not in log and "CPU EXCEPTION" not in log
    assert len(rows("QA_CART_VERSUS_COMPLETE menu_edges=6 ")) == 1
    clips = rows("CART_FMV family=versus ")
    assert len(clips) == 2 and all("decoded=47 " in row for row in clips), clips
    assert len(rows("UI_AV_START ")) == len(rows("UI_AV_END ")) == 1
    assert len(rows("OPTIONS open=1 ")) == len(rows("OPTIONS open=0 ")) == 3
    assert len(rows("AUDIO_RESET command=1 ")) == 3
    assert any(
        re.search(r"character1=0 character2=6 .*stage=3 cpu_mask=2 ", row)
        for row in rows("UI_MATCH ")
    )
    handoffs = rows("VS_HANDOFF_US ")
    assert len(handoffs) == 1, handoffs
    handoff = {key: int(value) for key, value in re.findall(r"(\w+)=(-?\d+)", handoffs[0])}
    check_stage_audio(
        handoff["scan_confirmed"],
        handoff["music_tick"],
        handoff["fight_cue_tick"],
        handoff["fight_tick"],
    )
    return {
        "portraits": clips,
        "versus": rows("UI_AV_END ")[0],
        "handoff": handoffs,
        "audio_gaps": rows("AUDIO_GAP "),
    }


def check_stage_audio(scan_confirmed, music_tick, fight_cue_tick, fight_tick):
    assert scan_confirmed and music_tick > 0, (scan_confirmed, music_tick)
    # The authored fight cue starts on Ready tick 32. Fight begins at tick 112.
    assert (fight_cue_tick - music_tick, fight_tick - music_tick) == (32, 112), (
        music_tick,
        fight_cue_tick,
        fight_tick,
    )


def ares_test(rom, qa):
    run = Ares(rom, label=rom.parent.name, executable=str(qa), run_for_ms=100000)
    try:
        run.wait("QA_CART_VERSUS_COMPLETE ", timeout=65)
        result = check(run.log_path.read_text())
    finally:
        run.close()
    gate = rom.parent / "ares-acceptance.json"
    gate.write_text(
        json.dumps(
            dict(passed=True, Ares_only=True, sha256=digest(rom), log=str(run.log_path), **result),
            indent=2,
        )
        + "\n"
    )
    return gate


def hardware_test(rom, gate, deployer, port, usb_trace, out):
    out.mkdir(exist_ok=True)
    sha = upload(rom, gate, out / "hardware-upload", deployer, port)
    if not usb_trace:
        result = read_passive_result(out, deployer, port)
        return dict(passed=True, physical_hardware=True, usb_trace=False, sha256=sha, **result)
    path = out / "hardware.log"
    with path.open("w") as log:
        process = subprocess.Popen(
            [str(deployer), "-p", port, "debug", "--no-writeback"],
            stdin=subprocess.PIPE,
            stdout=log,
            stderr=subprocess.STDOUT,
        )
        try:
            deadline = time.monotonic() + 75
            while time.monotonic() < deadline:
                text = path.read_text(errors="replace")
                if (
                    "QA_CART_VERSUS_COMPLETE " in text
                    or "ASSERTION FAILED:" in text
                    or "CPU EXCEPTION" in text
                ):
                    break
                assert process.poll() is None, "SummerCart log stream exited early"
                time.sleep(0.25)
            else:
                raise TimeoutError(f"No scripted completion in {path}")
        finally:
            if process.poll() is None:
                process.send_signal(signal.SIGINT)
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.terminate()
                process.wait(timeout=5)
    result = check(path.read_text(errors="replace"))
    return dict(passed=True, physical_hardware=True, sha256=sha, log=str(path), **result)


def read_passive_result(out, deployer, port):
    path = out / "versus-result.bin"
    deadline = time.monotonic() + 75
    while time.monotonic() < deadline:
        subprocess.run(
            [str(deployer), "-p", port, "dump", "0x03fef040", "52", str(path)],
            check=True,
            stdout=subprocess.DEVNULL,
            timeout=5,
        )
        (
            magic,
            frames,
            interval,
            menu_edges,
            tick,
            scan,
            music_us,
            load_us,
            queue_us,
            music_tick,
            fight_cue_tick,
            fight_tick,
            gaps,
        ) = struct.unpack(">13I", path.read_bytes())
        if magic == 0x4B495632:
            assert 0 < frames <= 47 and interval > 0 and menu_edges == 6 and tick > 112
            check_stage_audio(scan, music_tick, fight_cue_tick, fight_tick)
            return dict(
                versus_frames=frames,
                source_frames=47,
                skipped_frames=47 - frames,
                max_interval_us=interval,
                menu_edges=menu_edges,
                game_tick=tick,
                audio=dict(
                    scan_confirmed=bool(scan),
                    scan_to_music_dispatch_us=music_us,
                    stage_load_us=load_us,
                    queued_pcm_us=queue_us,
                    music_tick=music_tick,
                    fight_cue_tick=fight_cue_tick,
                    fight_tick=fight_tick,
                    gaps_before_fight=gaps,
                ),
            )
        time.sleep(1)
    raise TimeoutError("No scripted result in SummerCart memory")


def upload(rom, gate, output, deployer, port):
    sha = validate(rom, gate)
    subprocess.run(
        [
            sys.executable,
            str(Path(__file__).with_name("upload_summercart.py")),
            "--rom",
            str(rom),
            "--ares-acceptance",
            str(gate),
            "--expected-sha256",
            sha,
            "--output",
            str(output),
            "--deployer",
            str(deployer),
            "--port",
            port,
        ],
        check=True,
        pass_fds=CartridgeLock(port, "guarded upload").fds,
    )
    return sha


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--parent", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--hardware", action="store_true")
    parser.add_argument("--runs", type=int, default=1, choices=range(1, 11), metavar="1..10")
    parser.add_argument(
        "--usb-trace", action="store_true", help="Enable synchronous USB telemetry for diagnosis"
    )
    parser.add_argument(
        "--ares",
        type=Path,
        default=DEFAULT_ARES,
    )
    add_connection_arguments(parser)
    args = parser.parse_args()
    parent, out = args.parent.resolve(), args.output.resolve()
    parent_rom = parent / "Killer-Instinct.z64"
    parent_gate = parent / "ares-versus-acceptance.json"
    validate(parent_rom, parent_gate)
    rom = prepare(parent, out, args.usb_trace)
    gate = ares_test(rom, args.ares)
    if args.hardware:
        CartridgeLock(args.port, "versus capture").acquire()  # Held until exit.
        receipt = out / "hardware-acceptance.json"
        result = dict(physical_hardware=True, passed=False, runs=[])
        try:
            for run in range(args.runs):
                directory = out if args.runs == 1 else out / f"run-{run + 1}"
                result["runs"].append(
                    hardware_test(rom, gate, args.deployer, args.port, args.usb_trace, directory)
                )
                receipt.write_text(json.dumps(result, indent=2) + "\n")
        finally:
            result["passed"] = len(result["runs"]) == args.runs
            receipt.write_text(json.dumps(result, indent=2) + "\n")
            if any(
                json.loads(path.read_text()).get("rom_written")
                for path in out.glob("**/hardware-upload/acceptance.json")
            ):
                result["restored_sha256"] = upload(
                    parent_rom, parent_gate, out / "hardware-restore", args.deployer, args.port
                )
                receipt.write_text(json.dumps(result, indent=2) + "\n")
        print(json.dumps(result, indent=2))
    else:
        print(gate.read_text())


if __name__ == "__main__":
    main()
