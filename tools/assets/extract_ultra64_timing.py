#!/usr/bin/env python3
"""Recover Ultra64 scene83 visible-frame timing from original screen samples.

The two startup frames are identified by ordered visible changes/counter1/2;
frames2..91 additionally match768 original-renderer RGB samples each. This
does not claim new pixel parity for the startup buffers or the full screen.
"""

import argparse, csv, hashlib, json, struct, subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SIZE = 768 * 4


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def derive(capture, native):
    with (capture / "screen-samples.csv").open() as f:
        rows = list(csv.DictReader(f))
    data = (capture / "screen-samples.bin").read_bytes()
    assert len(data) == len(rows) * SIZE
    key = lambda b: tuple(v & 0xFFFFFF for v in struct.unpack("<768I", b))
    keys = [key(native[i * SIZE : (i + 1) * SIZE]) for i in range(92)]
    assert len(set(keys)) == 92
    lookup = {k: i for i, k in enumerate(keys)}
    changes = []
    previous = None
    for i, row in enumerate(rows):
        k = key(data[i * SIZE : (i + 1) * SIZE])
        if k != previous:
            changes.append(
                (int(row["callback"]), int(row["index"]), int(row["scene"]), lookup.get(k, -1))
            )
        previous = k
    at = next(i for i, x in enumerate(changes) if x[3] == 2)
    assert [x[3] for x in changes[at : at + 90]] == list(range(2, 92))
    assert [(x[1], x[2], x[3]) for x in changes[at - 2 : at]] == [(1, 83, -1), (2, 83, -1)]
    seq = changes[at - 2 : at + 90]
    end = changes[at + 90]
    assert len(seq) == 92 and end[2] == 85 and end[3] == -1
    start = seq[0][0]
    ticks = [x[0] - start for x in seq] + [end[0] - start]
    assert ticks[0] == 0 and all(b > a for a, b in zip(ticks, ticks[1:]))
    return ticks


def header(ticks):
    return (
        "/* Original v1.5d/default CPU scene83 visible-frame offsets.\n"
        " * Other media cadence stays provisional. See docs/code-layout.md. */\n"
        "#pragma once\nenum { KI_ULTRA64_FRAMES=92, KI_ULTRA64_TICKS=" + str(ticks[-1]) + " };\n"
        "static const unsigned short ki_ultra64_frame_starts[93]={\n "
        + ",".join(map(str, ticks))
        + "\n};\n"
    )


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("capture", "control", "bank", "output"):
        p.add_argument("--" + name, type=Path, required=True)
    p.add_argument("--header", type=Path, required=True)
    p.add_argument("--check", action="store_true")
    a = p.parse_args()
    a.output.mkdir(parents=True, exist_ok=False)
    binary = a.output / "samples"
    sample = a.output / "native-samples.bin"
    cmd = [
        "clang",
        "-std=c11",
        "-O2",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-I" + str(ROOT / "platform/desktop/macos"),
        "-I" + str(ROOT),
        str(ROOT / "tests/modern/ultra64_samples.c"),
        str(ROOT / "runtime/movie.c"),
        "-o",
        str(binary),
    ]
    subprocess.run(cmd, check=True, capture_output=True)
    subprocess.run([str(binary), str(a.bank), str(sample)], check=True)
    native = sample.read_bytes()
    assert len(native) == 92 * SIZE
    ticks = derive(a.capture, native)
    assert derive(a.control, native) == ticks
    assert (a.capture / "screen-samples.bin").read_bytes() == (
        a.control / "screen-samples.bin"
    ).read_bytes()
    text = header(ticks)
    if a.check:
        assert a.header.read_text() == text, "Timing table differs from the original"
    else:
        a.header.write_text(text)
    receipt = dict(
        passed=True,
        scene=83,
        frames=92,
        frame_starts_and_end=ticks,
        scene_ticks=ticks[-1],
        rgb_sample_identities=90 * 768,
        cold_restored_samples_exact=True,
        qualification="All92 visible frame intervals;90 decoded-frame identities; first2 ordered by original visible changes/counter1/2",
        source_identities={
            str(p.resolve()): sha(p)
            for c in (a.capture, a.control)
            for p in c.iterdir()
            if p.is_file()
        },
        native_bank_sha256=sha(a.bank),
        header_sha256=sha(a.header),
        command=cmd,
        limits=[
            "Original default-CPU timing, not physical cabinet timing validation",
            "Two startup buffer images and full-screen/all-frame pixel parity remain separate",
            "No timing change/acceptance for other movies or full attract chronology",
        ],
    )
    (a.output / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(
        json.dumps(dict(passed=True, frames=92, scene_ticks=ticks[-1], sample_identities=90 * 768))
    )


if __name__ == "__main__":
    main()
