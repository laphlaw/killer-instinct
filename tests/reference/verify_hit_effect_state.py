#!/usr/bin/env python3
"""Compare one-step native hit-effect state against captured arcade actor RAM."""

import argparse
import collections
import ctypes as C
import json
import re
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from arcade_inputs import require_directory

ACTOR_BYTES = 256
FRAME_BYTES = 32 * ACTOR_BYTES
GLOBALS_BYTES = 0x370


def actor_fields(actor):
    words = [
        struct.unpack_from("<i", actor, offset)[0] for offset in (4, 8, 12, 16, 60, 104, 108, 112)
    ]
    return [
        actor[0],
        *words[:4],
        actor[20],
        actor[24],
        actor[28],
        actor[32],
        struct.unpack_from("<b", actor, 36)[0],
        *words[4:],
        struct.unpack_from("<H", actor, 132)[0],
    ]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference-dir", type=Path, help="Root of the saved arcade captures")
    parser.add_argument("--captures", type=Path, help="Override the specific capture set directory")
    parser.add_argument(
        "--effect-bank", type=Path, default=ROOT / "assets/generated/hit-effects.bin"
    )
    parser.add_argument(
        "--output", type=Path, default=ROOT / "build/reference/hit-effect-state.json"
    )
    args = parser.parse_args()

    captures = args.captures
    if captures is None:
        captures = require_directory(
            parser, args.reference_dir, "--reference-dir", "ARCADE_REFERENCE_DIR"
        )
        captures = captures / "native-milestone3/hits"
    paths = sorted(captures.glob("*-effects.bin"))
    if not paths:
        parser.error(f"No *-effects.bin captures in {captures}")
    if not args.effect_bank.is_file() or args.effect_bank.stat().st_size == 0:
        parser.error(f"Missing or empty generated effect bank: {args.effect_bank}")
    size_match = re.search(
        r"^#define KI_FX_BYTES (\d+)u$",
        (ROOT / "core/generated/hit_effects_data.h").read_text(),
        re.MULTILINE,
    )
    if not size_match or args.effect_bank.stat().st_size != int(size_match[1]):
        parser.error(
            f"Effect bank size does not match the compiled effect data: {args.effect_bank}"
        )

    counts = collections.Counter()
    examples = []
    total = 0
    with tempfile.TemporaryDirectory(prefix="ki-hit-effects-") as temporary:
        library = Path(temporary) / "fx.so"
        subprocess.run(
            [
                "cc",
                "-O2",
                "-ffp-contract=off",
                "-shared",
                "-fPIC",
                "-I" + str(ROOT / "tests/render"),
                "-I" + str(ROOT),
                str(ROOT / "tests/render/hit_effects_host.c"),
                str(ROOT / "core/simulation/simulation.c"),
                "-lm",
                "-o",
                str(library),
            ],
            check=True,
        )
        native = C.CDLL(str(library))
        native.host_init.argtypes = [C.c_void_p]
        native.host_init.restype = None
        native.host_step.argtypes = [C.c_void_p] * 3
        native.host_step.restype = None
        bank = C.create_string_buffer(args.effect_bank.read_bytes())
        native.host_init(bank)
        for path in paths:
            capture = path.read_bytes()
            globals_path = path.with_name(path.name.removesuffix("-effects.bin") + "-globals.bin")
            globals_capture = globals_path.read_bytes()
            frames, remainder = divmod(len(capture), FRAME_BYTES)
            if remainder or frames < 2 or len(globals_capture) < frames * GLOBALS_BYTES:
                raise ValueError(f"Incomplete hit-effect capture: {path}")
            for tick in range(frames - 1):
                for slot in range(2, 32):
                    offset = tick * FRAME_BYTES + slot * ACTOR_BYTES
                    actor = capture[offset : offset + ACTOR_BYTES]
                    if actor[0] not in (17, 21):
                        continue
                    after = capture[offset + FRAME_BYTES : offset + FRAME_BYTES + ACTOR_BYTES]
                    victim = (struct.unpack_from("<I", actor, 56)[0] - 0x8808BC00) // ACTOR_BYTES
                    camera = struct.unpack_from("<ii", globals_capture, (tick + 1) * GLOBALS_BYTES)
                    (victim_position,) = struct.unpack_from(
                        "<i", capture, tick * FRAME_BYTES + (victim & 1) * ACTOR_BYTES + 104
                    )
                    params = (C.c_int32 * 3)(*camera, victim_position)
                    output = (C.c_int32 * 15)()
                    native.host_step(C.create_string_buffer(actor), params, output)
                    expected = actor_fields(after)
                    actual = list(output)
                    if not expected[0]:
                        expected, actual = expected[:1], actual[:1]
                    total += 1
                    for index, (want, got) in enumerate(zip(expected, actual)):
                        if want != got:
                            counts[index] += 1
                            if len(examples) < 30:
                                examples.append(
                                    dict(
                                        trial=path.stem,
                                        tick=tick,
                                        actor=slot,
                                        field=index,
                                        expected=want,
                                        actual=got,
                                        before=actor_fields(actor),
                                    )
                                )

    report = dict(
        passed=total > 0 and not counts,
        steps=total,
        field_mismatches=dict(counts),
        examples=examples,
    )
    if total == 0:
        report["error"] = "No eligible hit effects were compared"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
