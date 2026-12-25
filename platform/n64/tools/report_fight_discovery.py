#!/usr/bin/env python3
"""Rank real N64 fight telemetry from cold_boot_sweep.py and its saved plans."""

import argparse
from collections import Counter
import json
from pathlib import Path

from explore_fight_performance import (
    FIGHTERS,
    FRAME_BUDGET_US,
    STAGES,
    summarize_late_frames,
    summarize_scanout,
)

FULL_BUDGET_US = 16_955  # KPF3's stored late threshold in playthrough_log.h.
FULL_ORDER = (
    "time_at_or_below_50_us",
    "longest_slow_window_streak",
    "dips_over_20ms",
    "fraction_over_budget",
)
BOUNDED_ORDER = ("excess_budget_us", "over_20ms", "longest_over_20ms_streak")


def longest_streak(flags):
    longest = run = 0
    for flag in flags:
        run = run + 1 if flag else 0
        longest = max(longest, run)
    return longest


def slowest_display_window(ticks):
    """Count newly displayed ticks across each 60 consecutive refresh intervals."""
    if len(ticks) <= 60:
        return None
    advances = [a != b for a, b in zip(ticks, ticks[1:])]
    count = minimum = sum(advances[:60])
    start = 0
    for end in range(60, len(advances)):
        count += advances[end] - advances[end - 60]
        if count < minimum:
            minimum, start = count, end - 59
    return dict(
        new_ticks=minimum, first_field=start, first_tick=ticks[start], last_tick=ticks[start + 60]
    )


def full_display_totals(scans):
    """Weight bouts by captured time; judge only complete 60-refresh windows."""
    elapsed = sum(scan["elapsed_us"] for scan in scans)
    changes = sum(scan["displayed_tick_changes"] for scan in scans)
    complete = [w for scan in scans for w in scan["windows"] if w["fields"] == 60]
    return dict(
        bouts=len(scans),
        elapsed_us=elapsed,
        displayed_tick_changes=changes,
        displayed_tick_changes_per_second=changes * 1_000_000 / elapsed,
        complete_windows=len(complete),
        judged_us=sum(w["elapsed_us"] for w in complete),
        windows_below_50=sum(w["fps"] < 50 for w in complete),
        time_below_50_us=sum(w["elapsed_us"] for w in complete if w["fps"] < 50),
    )


def slow_display_windows(scanout, saved, case):
    """Join complete slow VI windows to retained SD samples by simulation tick."""
    samples = [
        sample
        for group in ("events", "dips", "peaks", "coverage")
        for sample in (saved or {}).get(group, [])
        if sample["interval_us"] > 0
    ]
    windows = []
    for index, window in enumerate(scanout["windows"]):
        if window["fields"] != 60 or window["fps"] >= 50:
            continue
        candidates = (
            sample
            for sample in samples
            if window["first_tick"] <= sample["tick"] <= window["end_tick"]
        )
        windows.append(
            dict(
                **case,
                window_index=index,
                **window,
                longest_retained_submission=max(
                    candidates, key=lambda s: s["interval_us"], default=None
                ),
            )
        )
    return windows


def full_metrics(measured, saved):
    metrics = dict(
        fps=measured["fps"],
        elapsed_us=measured["elapsed_us"],
        intervals=measured["intervals"],
        over_budget=measured["late"],
        fraction_over_budget=measured["late"] / measured["intervals"],
        peak_us=measured["peak_us"],
        omitted_events=measured["omitted"],
    )
    if saved is None:
        return metrics
    flags = [
        bucket["elapsed_us"] >= saved["bin_width_us"] - saved["bin_width_us"] // 10
        and bucket["intervals"] * 20_000 <= bucket["elapsed_us"]
        for bucket in saved["bins"]
    ]
    metrics.update(
        windows_at_or_below_50=sum(flags),
        time_at_or_below_50_us=sum(
            bucket["elapsed_us"] for bucket, slow in zip(saved["bins"], flags, strict=True) if slow
        ),
        longest_slow_window_streak=longest_streak(flags),
        window_width_us=saved["bin_width_us"],
        dips_over_20ms=len(saved["dips"]) + saved["omitted_dips"],
        sampled_dips=len(saved["dips"]),
        omitted_dips=saved["omitted_dips"],
        sampled_windows_below_50=len(saved["coverage"]),
    )
    return metrics


def bounded_metrics(frames):
    intervals = [frame["us"] for frame in frames]
    cadence = Counter(frame["vi"] for frame in frames if "vi" in frame)
    # Two submissions can show the same simulation tick. Keep that distinction
    # when judging a short effect that only lasts a handful of ticks.
    distinct_ticks = len({frame["tick"] for frame in frames})
    time_us = sum(intervals)
    times = summarize_late_frames(intervals)
    over_20ms_us = sum(us for us in intervals if us > 20_000)
    return dict(
        frames=len(frames),
        fps=len(frames) * 1_000_000 / time_us,
        distinct_simulation_ticks=distinct_ticks,
        repeated_tick_submissions=len(frames) - distinct_ticks,
        distinct_ticks_per_second=distinct_ticks * 1_000_000 / time_us,
        elapsed_us=time_us,
        peak_us=max(intervals),
        over_budget=sum(us > FRAME_BUDGET_US for us in intervals),
        longest_over_budget_streak=longest_streak(us > FRAME_BUDGET_US for us in intervals),
        excess_budget_us=round(sum(max(us - FRAME_BUDGET_US, 0) for us in intervals), 2),
        time_over_20ms_us=over_20ms_us,
        excess_20ms_us=over_20ms_us - 20_000 * times["over_20ms"],
        vi_intervals=dict(sorted(cadence.items())),
        missing_vi_intervals=len(frames) - cadence.total(),
        **times,
    )


def load_run(plan_path, folder):
    plan = json.loads(plan_path.read_text())
    result_path = folder / "results.json"
    result = json.loads(result_path.read_text()) if result_path.is_file() else {}
    if result.get("sha256", plan["sha256"]) != plan["sha256"]:
        raise ValueError(f"ROM SHA-256 in {result_path} differs from {plan_path}")
    full = plan.get("full_bouts", False)
    sd_path = folder / "playthrough.json"
    sd = json.loads(sd_path.read_text()) if full and sd_path.is_file() else {}
    saved = {bout["bout"]: bout for bout in sd.get("bouts", [])}
    measured = result.get("bouts" if full else "cases", [])
    observed = [(case if full else case["meta"], case) for case in measured]
    cases, missing, incomplete = [], [], []
    hardware = dict(
        plan=str(plan_path),
        results=str(result_path),
        sha256=plan["sha256"],
        playable_sha256=plan["playable_sha256"],
        full_bouts=full,
        missing=missing,
        incomplete=incomplete,
        rom_hash_recorded="sha256" in result,
        differences_from_ares=result.get("ares_state_differences"),
        unread_sd_bytes=sd.get("unread_bytes"),
    )
    actual = {int(meta["case"]): (meta, case) for meta, case in observed}
    if len(actual) != len(observed) or set(actual) - set(range(len(plan["cases"]))):
        raise ValueError(f"Invalid case indices in {result_path}")
    replay = plan.get("replay_source")
    for index, planned in enumerate(plan["cases"]):
        stage, p1, p2, seed, mode = planned
        row = dict(
            plan=str(plan_path),
            results=str(result_path),
            case=index,
            source_case=replay["case_indices"][index] if replay else index,
            plan_seed=plan["seed"],
            case_seed=seed,
            stage=STAGES[stage],
            fighters=[FIGHTERS[p1], FIGHTERS[p2]],
            mode=mode,
        )
        if index not in actual:
            missing.append(row)
            continue
        meta, case = actual[index]
        keys = ("stage", "p1", "p2", "seed") if full else ("stage", "p1", "p2", "seed", "mode")
        if tuple(int(meta[key]) for key in keys) != tuple(planned[: len(keys)]):
            raise ValueError(f"Case {index} in {result_path} differs from the plan")
        if int(meta["failed"]) or not (case["intervals"] if full else case["frames"]):
            incomplete.append({**row, "reason": "failed or missing submit intervals"})
            continue
        sd_bout = saved.get(index)
        if full and sd_bout is None:
            incomplete.append({**row, "reason": "missing SD timing windows"})
        if sd_bout and any(
            sd_bout[key] != case[key]
            for key in (*keys, "intervals", "elapsed_us", "late", "peak_us", "frames")
        ):
            raise ValueError(f"Case {index} in {sd_path} differs from {result_path}")
        if "scene" in case:
            row["scene"] = case["scene"]
        for key in ("script_events", "script_coverage"):
            if key in case:
                row[key] = case[key]
        row["gameplay"] = {key: meta[key] for key in ("state", "sound", "tick", "hits")}
        if full:
            row.update(full_metrics(case, sd_bout))
            if "scanout" in case:
                row["scanout"] = case["scanout"]
                slow = hardware.setdefault("slow_display_windows", [])
                slow.extend(
                    slow_display_windows(
                        case["scanout"],
                        sd_bout,
                        {key: row[key] for key in ("case", "case_seed", "stage", "fighters")},
                    )
                )
        else:
            frames = case["frames"]
            context = case.get("context", {})
            row.update(bounded_metrics(frames))
            if "scanout" in case:
                scan = summarize_scanout(case["scanout"])
                row["scanout"] = {k: v for k, v in scan.items() if k != "ticks"}
                row["scanout"]["slowest_60_refreshes"] = slowest_display_window(scan["ticks"])
            row["over_20ms_without_context"] = sum(
                frame["us"] > 20_000 and str(frame["f"]) not in context for frame in frames
            )
        cases.append(row)
    if full and (scans := [row["scanout"] for row in cases if "scanout" in row]):
        hardware["full_display_totals"] = full_display_totals(scans)
        hardware["slow_display_windows"].sort(key=lambda window: window["fps"])
        hardware["planned_bouts"] = len(plan["cases"])
    return plan, hardware, cases


def compare(runs):
    (before, _, first), (after, _, second) = runs
    if any(
        before.get(key) != after.get(key) for key in ("cases", "ticks", "full_bouts", "duel")
    ) or any(
        (before.get(key) or {}).get("sha256") != (after.get(key) or {}).get("sha256")
        for key in ("input_source", "scenes")
    ):
        raise ValueError("Before and after must use the same bout or scenario plan")
    after_cases = {row["case"]: row for row in second}
    keys = (
        (*FULL_ORDER, "over_budget", "fps")
        if before.get("full_bouts")
        else (*BOUNDED_ORDER, "over_budget", "excess_20ms_us", "time_over_20ms_us", "fps")
    )
    pairs = []
    for a in first:
        b = after_cases.get(a["case"])
        if b is None:
            continue
        pair = dict(
            case=a["case"],
            gameplay_matches=a["gameplay"] == b["gameplay"],
            change={key: b[key] - a[key] for key in keys if key in a and key in b},
        )
        if "scanout" in a and "scanout" in b:
            old, new = a["scanout"], b["scanout"]
            pair["display_change"] = {
                key: new[key] - old[key]
                for key in ("displayed_tick_changes_per_second", "longest_hold_fields")
            }
            if before.get("full_bouts"):
                old, new = full_display_totals([old]), full_display_totals([new])
                pair["display_change"].update(
                    (key, new[key] - old[key]) for key in ("windows_below_50", "time_below_50_us")
                )
        pairs.append(pair)
    return pairs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--run", nargs=2, metavar=("PLAN_JSON", "RESULT_DIR"), action="append", required=True
    )
    parser.add_argument(
        "--compare", action="store_true", help="Compare two same-console runs in before/after order"
    )
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.compare and len(args.run) != 2:
        parser.error("--compare requires exactly two --run inputs")
    runs = [load_run(Path(plan), Path(folder)) for plan, folder in args.run]
    full = [row for _, data, cases in runs if data["full_bouts"] for row in cases]
    bounded = [row for _, data, cases in runs if not data["full_bouts"] for row in cases]
    report = dict(
        bounded_refresh_budget_us=FRAME_BUDGET_US,
        full_bout_refresh_budget_us=FULL_BUDGET_US,
        window_definition="Near-complete SD timing windows averaging at most 50 submissions per second",
        dip_definition="Clusters of intervals over 20 ms, separated by at least 100 ms of recovery",
        full_bout_rank=sorted(
            full, key=lambda row: tuple(row.get(key, -1) for key in FULL_ORDER), reverse=True
        ),
        bounded_rank=sorted(
            bounded, key=lambda row: tuple(row[key] for key in BOUNDED_ORDER), reverse=True
        ),
        runs=[data for _, data, _ in runs],
        stages_without_full_bouts=sorted(set(STAGES.values()) - {row["stage"] for row in full}),
        fighters_without_full_bouts=sorted(
            set(FIGHTERS) - {fighter for row in full for fighter in row["fighters"]}
        ),
        stages_without_either_sample=sorted(
            set(STAGES.values()) - {row["stage"] for row in (*full, *bounded)}
        ),
        fighters_without_either_sample=sorted(
            set(FIGHTERS) - {fighter for row in (*full, *bounded) for fighter in row["fighters"]}
        ),
    )
    if args.compare:
        report["after_minus_before"] = compare(runs)
    output = json.dumps(report, indent=2) + "\n"
    if args.output:
        args.output.write_text(output)
    else:
        print(output, end="")


if __name__ == "__main__":
    main()
