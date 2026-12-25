#!/usr/bin/env python3
"""Check fused output coverage and eager startup in the combined epoch trial."""

import argparse
import json
import subprocess
import sys
from pathlib import Path

from build_background_unpack_trial import ident
from check_cumulative_stack_benchmark import rows


def coverage(prepared, mode):
    meta = json.loads((prepared / "build.json").read_text())
    runtime = meta["audio_runtime"]
    assert runtime["epoch_stack_only"] == 1
    assert runtime["lazy_epoch_only"] == 1
    assert runtime["logpcm_fused"] == runtime["logpcm_lazy_clear"] == mode
    acceptance = prepared / "evidence/ares-1/acceptance.json"
    gate = json.loads(acceptance.read_text())
    log = prepared / "evidence/ares-1/build/n64/audio-combo-ares.log"
    assert gate["passed"] and gate["Ares_only"]
    assert gate["ROM"] == ident(prepared / "ki-perf.z64")
    assert gate["log"] == ident(log)
    prelude, measured = log.read_text().split("CB_AUDIO_BEGIN ", 1)
    measured = measured.split("CB_COMPLETE ", 1)[0]
    for row in rows(prelude, "LOGPCM_FUSED"):
        assert row["enabled"] == row["windows"] == "0"
    fused = rows(measured, "LOGPCM_FUSED")
    direct = rows(measured, "VADPCM_DIRECT")
    assert len(fused) == len(direct) >= 2
    assert fused[0]["tick"] == "0" and fused[-1]["tick"] == "600"
    assert fused[0]["windows"] == "0"
    start = int(direct[0]["direct_windows"])
    assert int(fused[0]["reference_windows"]) == start
    previous = 0
    for f, d in zip(fused, direct):
        assert (f["tick"], f["frame"]) == (d["tick"], d["frame"])
        assert int(f["enabled"]) == mode and d["enabled"] == "1"
        count = int(f["windows"])
        assert count >= previous
        assert count == (int(d["direct_windows"]) - start) * mode
        assert int(f["reference_windows"]) + count == int(d["direct_windows"])
        previous = count
    total = int(direct[-1]["direct_windows"]) - start
    assert total > 0
    return dict(
        enabled=mode,
        fused_windows=previous,
        direct_windows=total,
        startup_fused_windows=0,
        acceptance=dict(path=str(acceptance), **ident(acceptance)),
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--control", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    assert not args.output.exists()
    checked = [coverage(args.control.resolve(), 0), coverage(args.candidate.resolve(), 1)]
    assert checked[0]["direct_windows"] == checked[1]["direct_windows"]
    subprocess.run(
        [
            sys.executable,
            str(Path(__file__).with_name("check_audio_logpcm_epoch_gate.py")),
            "--control",
            str(args.control),
            "--candidate",
            str(args.candidate),
            "--output",
            str(args.output),
        ],
        check=True,
    )
    result = json.loads(args.output.read_text())
    result["fused_coverage"] = checked
    result["stack_checker"] = dict(path=str(Path(__file__).resolve()), **ident(Path(__file__)))
    result["limits"] += (
        " Combined lazy-clear/fused-output trial; no attribution to either component alone."
    )
    args.output.write_text(json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
