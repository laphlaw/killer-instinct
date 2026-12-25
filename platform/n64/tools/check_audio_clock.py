#!/usr/bin/env python3
"""One virtual day of actual-DAC integer sample pacing; no physical queue claim."""

import hashlib
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / "build/n64-audio-clock"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = ROOT / "platform/n64/tests/host/audio_clock.c"
    header = ROOT / "platform/n64/src/audio/audio_clock.h"
    binary = OUT / "clock-check"
    flags = ["-O2", "-Wall", "-Wextra", "-Werror", "-I" + str(ROOT)]
    cpp = ["c++", "-std=c++17", "-x", "c++", *flags, "-fsyntax-only", str(source)]
    with (OUT / "cpp-build.log").open("w") as log:
        subprocess.run(cpp, stdout=log, stderr=subprocess.STDOUT, check=True)
    build = [
        "cc",
        "-std=c11",
        *flags,
        "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer",
        str(source),
        "-o",
        str(binary),
    ]
    with (OUT / "build.log").open("w") as log:
        subprocess.run(build, stdout=log, stderr=subprocess.STDOUT, check=True)
    log_path = OUT / "check.log"
    with log_path.open("w") as log:
        subprocess.run([str(binary)], stdout=log, stderr=subprocess.STDOUT, check=True)
    text = log_path.read_text()
    days = []
    for line in text.splitlines():
        if line.startswith("CLOCK_DAY "):
            days.append({key: int(value) for key, value in re.findall(r"(\w+)=(\d+)", line)})
    result = {
        key: int(value)
        for key, value in re.findall(
            r"(\w+)=(\d+)",
            next(line for line in text.splitlines() if line.startswith("CLOCK_COMPLETE ")),
        )
    }
    assert result["passed"] == 1 and result["tvs"] == 3 and len(days) == 3
    report = {
        "passed": True,
        "scope": __doc__,
        "days": days,
        "result": result,
        "build_command": build,
        "cpp_compile_command": cpp,
        "oracle": "unsigned128 exact rational prefix, independently multiplies tick count before division",
        "host_sanitizers": ["address", "undefined"],
        "hardware": False,
        "emulator": False,
        "limitations": "Samples are paced to the closest fixed AI DAC divider; no resampling or decoded-sample loss. Physical output clock accuracy, queue headroom, event timing and long-duration hardware stability remain separate.",
        "identities": {str(path): sha(path) for path in [source, header, Path(__file__)]},
        "log": str(log_path),
        "log_sha256": sha(log_path),
    }
    (OUT / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"passed": True, "days": days, "result": result}, indent=2))


if __name__ == "__main__":
    main()
