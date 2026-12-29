#!/usr/bin/env python3
"""Compare all eleven Arcade VS movies in the shortened-fight ROM with quiet Ares timings."""

import argparse
import hashlib
import json
from pathlib import Path
from uuid import uuid4

from ares import Ares, DEFAULT_ARES

BASELINE = Path(__file__).resolve().parents[1] / "tests/performance/versus-baseline.json"
# Two ticks per picture (~34 ms). Allow 4 ms of jitter on the worst interval
# and a single picture of drift over the whole movie.
INTERVAL_MARGIN_US = 4_000
DURATION_MARGIN_US = 34_000


def play(qa, baseline, runs):
    seen = set()
    for bout in range(11):
        qa.wait("UI_AV_START ", timeout=120)
        before = qa.wait("AUDIO ")
        video = qa.wait("UI_AV_END ")
        after = qa.wait("AUDIO ")
        match = qa.wait("UI_MATCH ", timeout=120)
        opponent = int(match["character2"])
        assert match["character1"] == baseline["fighter"] and match["cpu_mask"] == 2, match
        assert opponent in range(11) and opponent not in seen, (opponent, seen)
        seen.add(opponent)
        reference = baseline["opponents"][str(opponent)]
        run = dict(
            bout=bout,
            opponent=opponent,
            video=video,
            baseline=reference,
            audio_gaps=after["gaps"] - before["gaps"],
        )
        runs.append(run)
        print(f"VS bout {bout + 1} vs fighter {opponent}: {video}", flush=True)
        assert video["frames"] == baseline["frames"] and run["audio_gaps"] == 0, run
        limit = reference["max_interval_us"] + INTERVAL_MARGIN_US
        assert 0 < video["max_interval_us"] <= limit, run
        assert abs(video["elapsed_us"] - reference["elapsed_us"]) <= DURATION_MARGIN_US, run
        fight = qa.wait("QA_LADDER_SHORTEN ")
        assert fight["bout"] == bout and fight["fight_ticks"] >= 30, fight


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--ares", type=Path, default=DEFAULT_ARES)
    args = parser.parse_args()
    if not __debug__:
        parser.error("Run without Python optimization to enable assertions")
    baseline = json.loads(BASELINE.read_text())
    rom = args.rom.resolve(strict=True)
    digest = hashlib.sha256(rom.read_bytes()).hexdigest()
    args.output.mkdir(parents=True, exist_ok=False)
    qa = Ares(rom, f"vs-perf-{uuid4().hex[:8]}", executable=args.ares, save_dir=args.output)
    report = dict(
        passed=False,
        Ares_only=True,
        physical_hardware=False,
        rom=str(rom),
        sha256=digest,
        log=str(qa.log_path),
        baseline_sha256=baseline["rom_sha256"],
        runs=[],
    )
    try:
        play(qa, baseline, report["runs"])
        assert hashlib.sha256(rom.read_bytes()).hexdigest() == digest
        report["passed"] = True
    finally:
        qa.close()
        receipt = args.output / "acceptance.json"
        receipt.write_text(json.dumps(report, indent=2) + "\n")
        print(receipt)


if __name__ == "__main__":
    main()
