#!/usr/bin/env python3
"""Verify two scoped controller ports, benchmark and record 900 consecutive VIs.

The MP4 is 15 seconds at 60 frames/s. Capture repeats are retained: its nominal
rate is not claimed to be the native game's distinct rendered-frame rate.
"""

import argparse
import hashlib
import json
import re
import shutil
import statistics
import subprocess
import time
from pathlib import Path
from ares import Ares, ROOT


def state(line):
    return {k: float(v) for k, v in re.findall(r"(\w+)=(-?[\d.]+)", line)}


def summarize(rows):
    timing = [r["interval_us"] for r in rows if r.get("interval_us", 0) > 0]
    out = {
        "rendered_frames": len(rows),
        "measured_seconds": sum(timing) / 1e6,
        "render_fps": len(timing) * 1e6 / sum(timing),
    }
    out["simulation_ticks"] = int(rows[-1]["tick"] - rows[0]["tick"])
    out["elapsed_vi_count"] = int(rows[-1]["vi"] - rows[0]["vi"])
    # Rendering can repeat a simulation tick. Report that separately from FPS;
    # distinct tick states are a cadence proxy, not unique pixel/animation frames.
    if all(v["tick"] >= u["tick"] for u, v in zip(rows, rows[1:])):
        jumps = [int(v["tick"] - u["tick"]) for u, v in zip(rows, rows[1:])]
        presented = 1 + sum(jump > 0 for jump in jumps)
        out["simulation_tick_presentation"] = {
            "presented_states": presented,
            "presented_state_fps": presented * 1e6 / sum(timing),
            "repeated_tick_frames": sum(jump == 0 for jump in jumps),
            "skipped_ticks": sum(max(0, jump - 1) for jump in jumps),
            "maximum_tick_jump": max(jumps, default=0),
            "scope": "Monotonic sampled simulation ticks; not unique image count. Skipped ticks were simulated but not individually rendered.",
        }
    for key in [
        "interval_us",
        "us",
        "cpu_us",
        "prepare_us",
        "acquire_us",
        "draw_us",
        "sprite_us",
        "refs_us",
        "rsp_us",
        "warp_us",
        "prior_wait_us",
        "hud_us",
        "effects_us",
    ]:
        v = sorted(r[key] for r in rows if key in r)
        if v:
            out[key] = {
                "mean": statistics.mean(v),
                "median": statistics.median(v),
                "p95": v[min(len(v) - 1, int(len(v) * 0.95))],
                "max": max(v),
            }
    out["missed_vi_intervals"] = sum(max(0, int(r.get("dvi", 0)) - 1) for r in rows)
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ares", required=True, help="QA Ares from platform/n64/tools/build_ares_qa.py")
    p.add_argument("--rom", required=True)
    p.add_argument("--label", default="ki-demo")
    p.add_argument("--no-video", action="store_true")
    a = p.parse_args()
    raw = ROOT / "build/n64" / f"{a.label}-raw"
    raw.mkdir(parents=True, exist_ok=True)
    for f in raw.glob("*.png"):
        f.unlink()
    out = ROOT / "docs/videos" / f"{a.label}-15s.mp4"
    out.parent.mkdir(parents=True, exist_ok=True)
    started = time.time()
    extra = (
        ()
        if a.no_video
        else (
            "--screenshot-at-frame",
            ",".join(map(str, range(1, 5001))),
            "--screenshot-dir",
            str(raw) + "/",
        )
    )
    qa = Ares(a.rom, a.label, extra, executable=a.ares)
    report = {
        "rom_sha256": hashlib.sha256((ROOT / "build/n64" / a.rom).read_bytes()).hexdigest(),
        "emulator": str(Path(a.ares).resolve()),
        "emulator_sha256": hashlib.sha256(Path(a.ares).read_bytes()).hexdigest(),
        "emulator_settings": (ROOT / "platform/n64/tools/ares-stage-check.bml").read_text(),
        "emulator_settings_sha256": hashlib.sha256(
            (ROOT / "platform/n64/tools/ares-stage-check.bml").read_bytes()
        ).hexdigest(),
        "emulator_cli_mode": "headless; General/HomebrewMode=true; Nintendo64/ExpansionPak=true; no host audio/video blocking",
        "hardware": False,
        "captures_are_VI_samples_not_distinct_rendered_frames": True,
        "port_tests": [],
    }

    def latest():
        for f in (ROOT / "build/n64").glob("boot_*.png"):
            if f.stat().st_mtime >= started:
                f.replace(raw / f.name)
        return max((int(f.stem[5:]) for f in raw.glob("boot_*.png")), default=0)

    def press(button):
        qa.command(f"input press {button} 200")

    def debug_press(button, walk=False):
        qa.command("input hold p1:z 600000")
        if walk:
            qa.command("input hold p1:left 600000")
        press("p1:" + button)

    def reset():
        qa.command("input release all")
        press("p1:start")
        qa.wait("RESET ", lambda s: s["demo"] == 0)
        qa.command("input release all")
        return qa.wait("KI ", lambda s: s["demo"] == 0 and s["pad1"] == s["pad2"] == 0)

    try:
        report["memory"] = qa.wait("READY ", timeout=120)
        qa.wait("KI ", lambda s: s["tick"] >= 120)
        for port, direction in [(1, -1), (2, 1)]:
            before = reset()
            button = "left" if direction < 0 else "right"
            qa.command(f"input hold p{port}:{button} 600000")
            first = qa.wait(
                "KI ", lambda s: s[f"pad{port}"] == direction and s[f"pad{3 - port}"] == 0
            )
            after = qa.wait("KI ", lambda s: s["tick"] >= first["tick"] + 20)
            assert after[f"p{port}x"] != before[f"p{port}x"], (before, after)
            assert after[f"p{3 - port}x"] == before[f"p{3 - port}x"], (before, after)
            report["port_tests"].append(
                {
                    "port": port,
                    "direction": direction,
                    "before": before,
                    "after": after,
                    "passed": True,
                }
            )
        reset()
        debug_press("r", walk=True)
        qa.wait("RESET ", lambda s: s["demo"] == 1)
        qa.command("input release all")
        first = qa.wait("KI ", lambda s: s["demo"] == 1 and s["tick"] >= 1)
        # Startup emulation can advance while Python migrates capture files.
        # Anchor the ordinal to ordered emulator log events, not latest() time.
        capture_first = 0
        if not a.no_video:
            captured = 0
            for line in qa.lines:
                if line == "Captured screenshot":
                    captured += 1
                if line.startswith("KI ") and state(line).get("frame") == first["frame"]:
                    capture_first = captured + 1
                    break
            assert capture_first > 0, "Cannot align capture ordinal with native telemetry"
        last = qa.wait("KI ", lambda s: s["demo"] == 1 and s["tick"] >= 886, timeout=180)
        rows = [state(l) for l in qa.lines if l.startswith("KI ") and state(l).get("demo") == 1]
        rows = [r for r in rows if first["frame"] <= r["frame"] <= last["frame"]]
        report["baseline"] = summarize(rows)
        report["baseline"]["first"] = first
        report["baseline"]["last"] = last
        if not a.no_video:
            deadline = time.monotonic() + 60
            while latest() < capture_first + 899:
                if time.monotonic() > deadline:
                    raise TimeoutError("Not enough consecutive VI captures")
                time.sleep(0.05)
            frames = ROOT / "build/n64" / f"{a.label}-frames"
            frames.mkdir(exist_ok=True)
            for i in range(900):
                f = raw / f"boot_{capture_first + i}.png"
                assert f.exists(), f
                shutil.copyfile(f, frames / f"{i:04d}.png")
            report["capture"] = {
                "first_ordinal": capture_first,
                "frames": 900,
                "nominal_video_hz": 60,
                "duration_seconds": 15,
                "alignment": "First capture after native first demo telemetry, using ordered screenshot events in emulator log",
            }
            hashes = [
                hashlib.sha256((frames / f"{i:04d}.png").read_bytes()).hexdigest()
                for i in range(900)
            ]
            report["capture"]["unique_png_images"] = len(set(hashes))
            report["capture"]["consecutive_identical_images"] = sum(
                a == b for a, b in zip(hashes, hashes[1:])
            )
            report["capture"]["image_count_note"] = (
                "Identical images may be repeated VIs or separately rendered unchanged animation; use native telemetry for actual render counts."
            )
        reset()
        debug_press("l")
        qa.wait("KI ", lambda s: s["profile"] == 1)
        qa.command("input release all")
        debug_press("r", walk=True)
        qa.wait("RESET ", lambda s: s["demo"] == 1)
        profile_start = len(qa.lines)
        qa.command("input release all")
        qa.wait(
            "KI ", lambda s: s["demo"] == 1 and s["profile"] == 1 and s["tick"] >= 886, timeout=180
        )
        rows = [
            state(l)
            for l in qa.lines[profile_start:]
            if l.startswith("KI ") and state(l).get("profile") == 1
        ]
        report["serial_profile"] = summarize(rows)
        heap = [state(l) for l in qa.lines if l.startswith("HEAP ")]
        if heap:
            report["heap_samples"] = heap
            report["heap_peak"] = {
                "used": max(r["used"] for r in heap),
                "minimum_free": min(r["free"] for r in heap),
                "maximum_fragmented": max(r["fragmented"] for r in heap),
                "sample_interval_frames": 60,
            }
    finally:
        qa.close()
    if not a.no_video:
        subprocess.run(
            [
                "ffmpeg",
                "-hide_banner",
                "-loglevel",
                "error",
                "-y",
                "-framerate",
                "60",
                "-i",
                str(frames / "%04d.png"),
                "-frames:v",
                "900",
                "-vf",
                "scale=320:240:flags=neighbor,scale=960:720:flags=neighbor,setsar=1",
                "-c:v",
                "libx264",
                "-preset",
                "medium",
                "-crf",
                "17",
                "-pix_fmt",
                "yuv420p",
                "-movflags",
                "+faststart",
                str(out),
            ],
            check=True,
        )
        meta = json.loads(
            subprocess.check_output(
                [
                    "ffprobe",
                    "-v",
                    "error",
                    "-show_entries",
                    "format=duration:stream=width,height,nb_frames,r_frame_rate",
                    "-of",
                    "json",
                    str(out),
                ]
            )
        )
        assert (
            float(meta["format"]["duration"]) == 15 and int(meta["streams"][0]["nb_frames"]) == 900
        )
        report["media"] = meta
        report["video_sha256"] = hashlib.sha256(out.read_bytes()).hexdigest()
    (ROOT / "build/n64" / f"{a.label}-report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
