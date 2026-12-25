#!/usr/bin/env python3
"""Audit epoch-gated logPCM prefetch ownership and exact-output cost evidence."""

import argparse
import json
import subprocess
import sys
from pathlib import Path

from build_background_unpack_trial import ident
from check_cumulative_stack_benchmark import rows


def audit_log(text, mode, require_work=True):
    assert mode in (0, 1)
    prelude, measured = text.split("CB_AUDIO_BEGIN ", 1)
    measured = measured.split("CB_COMPLETE ", 1)[0]
    counters = ("scheduled", "consumed", "late", "discarded")
    for r in rows(prelude, "LOGPCM_PREFETCH"):
        assert r["enabled"] == "0"
        assert all(int(r[k]) == 0 for k in (*counters, "pending"))
    rr, pcm = rows(measured, "LOGPCM_PREFETCH"), rows(measured, "LOGPCM")
    assert len(rr) == len(pcm) >= 2
    assert rr[0]["tick"] == "0" and rr[-1]["tick"] == "600"
    assert all(int(rr[0][k]) == 0 for k in (*counters, "pending"))
    for r, p in zip(rr, pcm):
        assert (r["frame"], r["tick"]) == (p["frame"], p["tick"])
        assert int(r["enabled"]) == mode
        assert r["memory_bytes"] == p["cache_bytes"] == "16384"
        assert r["extra_cache_bytes"] == "8192"
        scheduled, consumed, late, discarded, pending = (int(r[k]) for k in (*counters, "pending"))
        assert scheduled == consumed + discarded + pending
        assert 0 <= late <= consumed and 0 <= pending <= 8
        assert all(int(r[k]) >= 0 for k in counters)
        assert int(p["bytes"]) == 1024 * int(p["reads"])
        assert scheduled <= int(p["reads"]) - int(pcm[0]["reads"])
        if not mode or not require_work:
            assert scheduled == consumed == late == discarded == pending == 0
    for a, b in zip(rr, rr[1:]):
        assert all(int(b[k]) >= int(a[k]) for k in counters)
    if mode and require_work:
        assert int(rr[-1]["consumed"]) > 0
    return dict(
        mode=mode,
        final=rr[-1],
        reads=int(pcm[-1]["reads"]) - int(pcm[0]["reads"]),
        bytes=int(pcm[-1]["bytes"]) - int(pcm[0]["bytes"]),
        windows=int(pcm[-1]["windows"]) - int(pcm[0]["windows"]),
    )


def inspect(prepared, mode):
    meta = json.loads((prepared / "build.json").read_text())
    assert meta["audio_runtime"]["logpcm_prefetch"] == mode
    assert meta["audio_runtime"]["logpcm_cache_bytes"] == 16384
    acceptance = prepared / "evidence/ares-1/acceptance.json"
    gate = json.loads(acceptance.read_text())
    log = prepared / "evidence/ares-1/build/n64/audio-combo-ares.log"
    assert gate["passed"] and gate["Ares_only"]
    assert gate["ROM"] == ident(prepared / "ki-perf.z64") and gate["log"] == ident(log)
    result = audit_log(log.read_text(), mode)
    result["acceptance"] = dict(path=str(acceptance), **ident(acceptance))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--control", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    assert not args.output.exists()
    control, candidate = args.control.resolve(), args.candidate.resolve()
    c, t = inspect(control, 0), inspect(candidate, 1)
    assert c["windows"] == t["windows"] > 0
    assert t["reads"] == c["reads"] + int(t["final"]["discarded"]) + int(t["final"]["pending"])
    from check_audio_logpcm_epoch_stack import coverage
    from check_audio_logpcm_epoch_gate import inspect as epoch_inspect

    fused = [coverage(control, 1), coverage(candidate, 1)]
    ce, _ = epoch_inspect(control, 1)
    te, _ = epoch_inspect(candidate, 1)
    for key in ("pre_audio", "pre_events", "pre_matches"):
        assert ce[key] == te[key], key
    for key in ("pre_windows", "pre_elided", "pre_native_clears", "pre_eager"):
        assert ce["snapshot"][key] == te["snapshot"][key], key
    subprocess.run(
        [
            sys.executable,
            str(Path(__file__).with_name("screen_audio_tick.py")),
            "--control",
            str(control),
            "--candidate",
            str(candidate),
            "--include-event-handling",
            "--output",
            str(args.output),
        ],
        check=True,
    )
    result = json.loads(args.output.read_text())
    result.update(
        prefetch_coverage=dict(control=c, candidate=t),
        fused_coverage=fused,
        startup_activation_delta_ticks=int(te["snapshot"]["activation_ticks"])
        - int(ce["snapshot"]["activation_ticks"]),
        checker=dict(path=str(Path(__file__).resolve()), **ident(Path(__file__))),
    )
    result["limits"] += (
        " Both arms retain epoch lazy clearing and fused output. "
        "Prefetch can issue unconsumed future reads; byte counts need not match. "
        "Matching startup work does not establish identical VI/display queue phase."
    )
    args.output.write_text(json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
