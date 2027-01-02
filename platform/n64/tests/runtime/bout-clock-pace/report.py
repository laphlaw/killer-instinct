"""Report first-bout presentation cadence separately from decision fidelity."""

import argparse
from pathlib import Path


def fields(line):
    return dict(field.split("=", 1) for field in line.split()[1:])


def read(path, updates):
    lines = path.read_text().splitlines()
    starts = [fields(line) for line in lines if line.startswith("CASTLE_START ")]
    if len(starts) != 1 or starts[0]["level"] != "13":
        raise ValueError(f"{path}: expected one level-13 opening")
    if any(line.startswith(("BOUT ", "BOUT_STOP", "KI_PERF ")) for line in lines):
        raise ValueError(f"{path}: unexpected tracing or provider stop")
    rows = [
        {k: int(v, 16 if k == "rng" else 10) for k, v in fields(line).items()}
        for line in lines
        if line.startswith("CASTLE_PACE ")
    ]
    if len(rows) != 2 or any(row["err"] or row["heap"] <= 0 for row in rows):
        raise ValueError(f"{path}: missing boundary or gameplay error")
    ready, end = rows
    if not 80 <= ready["tick"] < end["tick"] == updates or ready["first"] != end["first"]:
        raise ValueError(f"{path}: unexpected update boundaries")
    active = {k: end[k] - ready[k] for k in ("vi", "shown", "tick", "cpu", "acq")}
    if min(active.values()) < 0 or not active["vi"] or not active["shown"]:
        raise ValueError(f"{path}: invalid frame or timing counters")
    return starts[0]["seed"], end, active


def report(label, end, active):
    print(
        f"{label}  {end['shown']} submissions over {end['vi'] - end['first']} VI intervals, "
        f"longest gap {end['max_gap']} VI, heap free {end['heap']} bytes"
    )
    print(
        f"  After READY boundary  {active['tick']} updates, "
        f"{active['shown']} submissions in {active['vi']} VI, "
        f"CPU {active['cpu']/active['tick']:.0f} us/update, "
        f"acquire {active['acq']/active['tick']:.0f} us/update"
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("clock", type=Path)
    parser.add_argument("verified_trace", type=Path)
    parser.add_argument("--canyon", action="store_true", help="464-update free-play Canyon control")
    args = parser.parse_args()
    updates = 464 if args.canyon else 818
    if args.baseline.samefile(args.clock):
        raise ValueError("Two separate capture logs are required")
    seed, base, normal = read(args.baseline, updates)
    other, clock, active = read(args.clock, updates)
    trace = [
        line.split()
        for line in args.verified_trace.read_text().splitlines()
        if line.startswith("BOUT ")
    ]
    if len(trace) != updates or any(int(row[1]) != t for t, row in enumerate(trace)):
        raise ValueError(f"Expected the verified {updates}-update N64 decision trace")
    if seed != other or clock["rng"] != int(trace[-1][7], 16):
        raise ValueError("Opening seeds differ or clock RNG diverged from the trace")
    report("Baseline", base, normal)
    report("Clock", clock, active)


if __name__ == "__main__":
    main()
