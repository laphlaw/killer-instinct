#!/usr/bin/env python3
"""Production N64 asset routing with host stdio/mocked libdragon; synthetic data."""

import json
from pathlib import Path
import re
import subprocess
import tempfile

from workspace import ROOT, file_sha256 as sha

OUT = ROOT / "build/n64-asset-backend"


def invoke(command, log, cwd=ROOT):
    with log.open("w") as stream:
        return subprocess.run(command, cwd=cwd, stdout=stream, stderr=subprocess.STDOUT)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = ROOT / "platform/n64/src/io/assets_sd.c"
    test = ROOT / "platform/n64/tests/host/assets.c"
    mock = ROOT / "platform/n64/tests/host/assets_mock/libdragon.h"
    flags = [
        "cc",
        "-std=c11",
        "-O1",
        "-g",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer",
        "-I" + str(mock.parent),
        "-I" + str(ROOT),
        "-I" + str(source.parent),
    ]
    binary = OUT / "assets-check"
    build = flags + [str(source), str(test), "-o", str(binary)]
    assert invoke(build, OUT / "build.log").returncode == 0
    results = []

    def fixture(directory, case, marker):
        rom = directory / "rom:"
        sd = directory / "sd:/ki-port/assets"
        rom.mkdir(parents=True)
        sd.mkdir(parents=True)
        a = bytes((i * 73 + i // 31 + 19) & 255 for i in range(8329))
        b = bytes((i * 29 + i // 17 + 91) & 255 for i in range(8329))
        (rom / "bank.bin").write_bytes(a)
        (rom / "only-rom.bin").write_bytes(b)
        (sd / "bank.bin").write_bytes(b)
        (directory / "expected.bin").write_bytes(b if case == "sd" else a)
        if marker is not None:
            (sd / "asset-set.txt").write_bytes(marker)

    cases = [
        ("rom", None),
        ("mounted-no-marker", None),
        ("sd", b"KI-N64-ASSETS-1\n"),
        ("bad-marker", b""),
        ("bad-marker", b"KI-N64-ASSETS-2\n"),
        ("bad-marker", b"KI-N64-ASSETS-1"),
        ("bad-marker", b"X" * 64 + b"\n"),
    ]
    for index, (case, marker) in enumerate(cases):
        with tempfile.TemporaryDirectory(prefix="ki-assets-") as temporary:
            fixture(Path(temporary), case, marker)
            log = OUT / f"case-{index}-{case}.log"
            run = [str(binary), case]
            assert invoke(run, log, Path(temporary)).returncode == 0, str(log)
            assert "ASSET_COMPLETE passed=1" in log.read_text()
            results.append(
                dict(
                    case=case,
                    marker_hex=None if marker is None else marker.hex(),
                    log=str(log),
                    log_sha256=sha(log),
                )
            )
    # Root fixed the observed SD fread element-count bug before this harness was
    # built. Reproduce that exact old expression as a named compiled control;
    # other current code (including its new extent guard) remains unchanged.
    shared = source.with_name("files.inc")
    current = shared.read_text()
    old = "fread(out, size, count, f->file)"
    repaired = "fread(out, 1, (size_t)size * count, f->file)"
    assert current.count(repaired) == 1
    control = OUT / "old-sd-read"
    control.mkdir(exist_ok=True)
    (control / shared.name).write_text(current.replace(repaired, old))
    before = control / source.name
    before.write_text(source.read_text())
    wrong = OUT / "assets-old-sd-read"
    control_build = flags + [str(before), str(test), "-o", str(wrong)]
    assert invoke(control_build, OUT / "old-read-build.log").returncode == 0
    with tempfile.TemporaryDirectory(prefix="ki-assets-before-") as temporary:
        fixture(Path(temporary), "sd", b"KI-N64-ASSETS-1\n")
        log = OUT / "old-read-rejected.log"
        result = invoke([str(wrong), "sd"], log, Path(temporary))
        assert result.returncode != 0 and "READ_CONTRACT got=3 expected=6" in log.read_text()
    report = {
        "passed": True,
        "scope": __doc__,
        "build_command": build,
        "cases": results,
        "old_expression_control": {
            "scope": "Reconstructed prior SD read expression; other current code retained.",
            "rejected": True,
            "source": str(before),
            "source_sha256": sha(before),
            "log": str(log),
            "log_sha256": sha(log),
        },
        "host_sanitizers": ["address", "undefined"],
        "hardware": False,
        "emulator": False,
        "identities": {
            str(path): sha(path)
            for path in [
                source,
                shared,
                ROOT / "platform/n64/src/io/assets.h",
                test,
                mock,
                Path(__file__),
            ]
        },
    }
    (OUT / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            {"passed": True, "cases": len(results), "old_sd_element_count_rejected": True}, indent=2
        )
    )


if __name__ == "__main__":
    main()
