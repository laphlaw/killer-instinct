#!/usr/bin/env python3
"""Run the checks that compile shipped code for this machine and need no emulator."""

import argparse
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
N64 = "platform/n64/tools/"
CHECKS = (
    "platform/n64/tests/hardware/test_audio_exact_hardware_runner.py",
    N64 + "check_audio_clock.py",
    N64 + "check_core_replay.py",
    N64 + "check_fixed_stage.py",
    N64 + "check_session_rematch.py",
    N64 + "verify/check_asset_backend.py",
    "tests/tools/test_combat_descriptor_bytes.py",
    "tests/tools/test_core_paths.py",
    "tools/verify/check_elevation_projection.py",
    "tools/verify/verify_damage.py",
)
CHECKS_WITH_OUTPUT = {
    N64 + "verify/check_additive_clipping.py": "--out",
    N64 + "verify/check_cart64_backend.py": "--output",
    N64 + "check_audio_twiddle.py": "--output",
    N64 + "check_background_half_domain_host.py": "--output",
    N64 + "check_frame_normalize.py": "--output",
    N64 + "check_layered_panorama.py": "--output",
    N64 + "check_scenery_sampler.py": "--output",
    N64 + "verify/check_frontend_game.py": "--output",
    N64 + "verify/check_rooftop_clip.py": "--output",
    "tools/verify/check_character_sound_data.py": "--output",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True, help="New directory for logs")
    names = [Path(path).stem for path in (*CHECKS, *CHECKS_WITH_OUTPUT)]
    parser.add_argument("--only", nargs="+", choices=names, help="Run only these checks")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True)
    failed = []
    selected = [
        path
        for path in (*CHECKS, *CHECKS_WITH_OUTPUT)
        if not args.only or Path(path).stem in args.only
    ]
    for path in selected:
        name = Path(path).stem
        command = [sys.executable, str(ROOT / path)]
        if path in CHECKS_WITH_OUTPUT:
            command += [CHECKS_WITH_OUTPUT[path], str(out / name)]
        with (out / f"{name}.log").open("w") as log:
            passed = not subprocess.run(
                command, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT
            ).returncode
        print(f"{'PASS' if passed else 'FAIL'}  {path}", flush=True)
        if not passed:
            failed.append(path)
    print(f"{len(selected) - len(failed)} passed, {len(failed)} failed")
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
