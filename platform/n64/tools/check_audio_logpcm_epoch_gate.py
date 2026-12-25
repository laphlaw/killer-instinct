#!/usr/bin/env python3
"""Audit identical eager startup before measured lazy-clear activation."""

import argparse
import json
import subprocess
import sys
from pathlib import Path

from build_background_unpack_trial import ident
from check_audio_logpcm_lazy_clear import capture
from check_cumulative_stack_benchmark import rows


def inspect(prepared, mode):
    meta = json.loads((prepared / "build.json").read_text())
    assert meta["audio_runtime"]["lazy_epoch_only"] == 1
    assert meta["audio_runtime"]["logpcm_lazy_clear"] == mode
    acceptance = prepared / "evidence/ares-1/acceptance.json"
    gate = json.loads(acceptance.read_text())
    assert gate["passed"] and gate["Ares_only"]
    log = prepared / "evidence/ares-1/build/n64/audio-combo-ares.log"
    coverage = capture(prepared, acceptance, log)
    prelude, measured = log.read_text().split("CB_AUDIO_BEGIN ", 1)
    measured = measured.split("CB_COMPLETE ", 1)[0]
    before = rows(prelude, "LOGPCM_LAZY_EPOCH")
    after = rows(measured, "LOGPCM_LAZY_EPOCH")
    # This bounded benchmark normally emits Native reports only at epoch0/600.
    # The activation snapshot must therefore prove coverage even with no earlier rows.
    assert len(after) >= 2 and after[0]["tick"] == "0" and after[-1]["tick"] == "600"
    fields = (
        "active",
        "activation_ticks",
        "pre_windows",
        "pre_elided",
        "pre_native_clears",
        "pre_eager",
    )
    for r in before:
        assert all(r[k] == "0" for k in fields)
    for r in rows(prelude, "LOGPCM_LAZY_CLEAR"):
        assert r["enabled"] == r["elided"] == r["native_clears"] == "0"
        assert r["windows"] == r["eager"]
    snapshot = {k: after[0][k] for k in fields}
    assert snapshot["active"] == "1" and int(snapshot["activation_ticks"]) > 0
    assert int(snapshot["pre_windows"]) > 0 and snapshot["pre_windows"] == snapshot["pre_eager"]
    assert snapshot["pre_elided"] == snapshot["pre_native_clears"] == "0"
    for r in after:
        assert {k: r[k] for k in fields} == snapshot
    first = rows(measured, "LOGPCM_LAZY_CLEAR")[0]
    assert first["windows"] == snapshot["pre_windows"] and first["eager"] == snapshot["pre_eager"]
    assert first["elided"] == first["native_clears"] == "0"
    pre_audio = [
        {k: r[k] for k in ("frame", "tick", "samples", "events", "pcm_fnv", "source_silent")}
        for r in rows(prelude, "AUDIO")
    ]
    assert int(gate["audio_begin"]["samples"]) > 0
    return dict(
        snapshot=snapshot,
        pre_audio=pre_audio,
        prelude_report_count=len(before),
        startup_coverage_basis="Positive pre_windows all classified eager, zero elided/native clears, and activation-time assertions; optional earlier report rows also checked.",
        pre_events=rows(prelude, "AUDIO_EVENT"),
        pre_matches=rows(prelude, "UI_MATCH"),
        pre_ui_states=rows(prelude, "UI_STATE"),
        begin_audio=gate["audio_begin"],
        coverage=coverage,
    ), gate


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--control", type=Path, required=True)
    p.add_argument("--candidate", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    assert not a.output.exists()
    c, cg = inspect(a.control.resolve(), 0)
    t, tg = inspect(a.candidate.resolve(), 1)
    for key in ("pre_audio", "pre_events", "pre_matches"):
        assert c[key] == t[key], key
    for key in ("samples", "events", "pcm_fnv", "source_silent"):
        assert c["begin_audio"][key] == t["begin_audio"][key], key
    counter_keys = ("pre_windows", "pre_elided", "pre_native_clears", "pre_eager")
    assert all(c["snapshot"][k] == t["snapshot"][k] for k in counter_keys)
    timestamp_delta = int(t["snapshot"]["activation_ticks"]) - int(
        c["snapshot"]["activation_ticks"]
    )
    startup_match = timestamp_delta == 0
    screen = a.output.with_name(a.output.stem + "-audio-screen.json")
    assert not screen.exists()
    subprocess.run(
        [
            sys.executable,
            str(Path(__file__).with_name("screen_audio_tick.py")),
            "--control",
            str(a.control),
            "--candidate",
            str(a.candidate),
            "--include-event-handling",
            "--output",
            str(screen),
        ],
        check=True,
    )
    cost = json.loads(screen.read_text())
    cs = {r["window"]: r for r in cg["summary"]}
    ts = {r["window"]: r for r in tg["summary"]}
    fps = {
        k: dict(
            control=cs[k]["rendered_FPS"],
            candidate=ts[k]["rendered_FPS"],
            gain=ts[k]["rendered_FPS"] - cs[k]["rendered_FPS"],
        )
        for k in cs
    }
    result = dict(
        correctness_passed=True,
        startup_timestamp_exact=startup_match,
        activation_delta_ticks=timestamp_delta,
        control=c,
        candidate=t,
        FPS=fps,
        audio_screen=dict(path=str(screen), **ident(screen)),
        hardware_cost_screen_passed=cost["recommend_hardware"],
        limits="Epoch-only activation preserves original clock/debt and every tick. "
        "Matching startup timestamps/counters is evidence against startup bias, "
        "not proof of identical hidden display queue state. Subsequent phase "
        "changes are real consequences of the optimization. Ares only.",
    )
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(json.dumps(result, indent=2) + "\n")
    print(
        json.dumps(
            {
                k: result[k]
                for k in (
                    "startup_timestamp_exact",
                    "activation_delta_ticks",
                    "FPS",
                    "hardware_cost_screen_passed",
                )
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
