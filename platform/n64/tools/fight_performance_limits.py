"""Average fight measurements over link layouts and decide whether a build got slower.

Moving code without changing it moves Ares timing through the cache. Eight
harmless layouts of one build differed by up to 3.8 fps in a single case and
0.35 fps over the sweep mean. Averages of four differed by 1.0 and 0.2.
Limits are above that, so use four layouts on each side.
"""

from statistics import fmean
import sys

LAYOUTS = 4
GAMEPLAY = ("mask", "tick", "state", "sound", "events", "hits")
AUDIO = ("gaps", "missing", "source_silent", "cache_errors")
# How much worse a value may get: the mean over a suite, and any one case.
LIMITS = {
    "parent": {
        "suite": {"fps": 0.25, "p95_ms": 0.4, "peak_ms": 1.0, "load": 0.05},
        "case": {"fps": 1.25, "p95_ms": 3.5, "peak_ms": 5.0, "load": 0.15},
    },
    "cumulative": {
        "suite": {"fps": 0.5, "p95_ms": 0.5, "peak_ms": 1.5, "load": 0.05},
        "case": {"fps": 1.25, "p95_ms": 3.5, "peak_ms": 5.0, "load": 0.15},
    },
}
TIMING = ("fps", "p95_ms", "peak_ms")


def summarize(plan, reports):
    """Combine runs of one plan in several layouts. Gameplay must match in all of them."""
    rows = []
    for case, samples in zip(
        plan["cases"], zip(*(r["cases"] for r in reports), strict=True), strict=True
    ):
        first = samples[0]
        if any(
            [int(s["meta"][k]) for k in ("stage", "p1", "p2", "seed", "mode")] != case
            for s in samples
        ):
            raise ValueError(f"Measurement differs from planned case {case}")
        if any(
            int(s["meta"]["failed"])
            or "fps" not in s["summary"]
            or not plan.get("scenes")
            and int(s["meta"]["tick"]) != plan["ticks"]
            for s in samples
        ):
            raise ValueError(f"Incomplete measurement for case {case}")
        events = {k: first[k] for k in ("scene", "script_events") if k in first}
        gameplay = {k: first["meta"][k] for k in GAMEPLAY} | events
        for s in samples:
            other = {k: s["meta"][k] for k in GAMEPLAY} | {k: s[k] for k in events}
            if other != gameplay:
                raise ValueError(f"Gameplay of case {case} depends on the link layout")
        rows.append(
            dict(
                name=first.get("scene", {}).get("name", f"{case[0]}:{case[1]}v{case[2]}:{case[4]}"),
                case=case,
                gameplay=gameplay,
                timing={k: round(fmean(s["summary"][k] for s in samples), 3) for k in TIMING},
                audio={k: max(int(s.get("audio", {}).get(k, 0)) for s in samples) for k in AUDIO},
            )
        )
    loads = [r.get("loads", {}) for r in reports]
    return dict(
        layouts=len(reports),
        cases=rows,
        load_us={str(k): round(fmean(x[k] for x in loads)) for k in loads[0]},
    )


def worse(key, before, after):
    """How much worse, as a positive number. Frame rate drops; times rise."""
    return (
        before - after
        if key == "fps"
        else (after / before - 1 if key == "load" else after - before)
    )


def compare(before, after, kind):
    """Return gameplay differences and limit violations between two summaries."""
    limits = LIMITS[kind]
    gameplay, violations = [], []
    if [c["case"] for c in before["cases"]] != [c["case"] for c in after["cases"]]:
        raise ValueError("The two runs measured different cases")
    changes = {k: [] for k in TIMING}
    for a, b in zip(before["cases"], after["cases"], strict=True):
        if a["gameplay"] != b["gameplay"]:
            gameplay.append(
                f"{a['name']}: gameplay differs: "
                + ", ".join(
                    f"{k} {a['gameplay'].get(k)} to {b['gameplay'].get(k)}"
                    for k in b["gameplay"]
                    if a["gameplay"].get(k) != b["gameplay"].get(k)
                )
            )
        for k in TIMING:
            change = worse(k, a["timing"][k], b["timing"][k])
            changes[k].append(change)
            if change > limits["case"][k]:
                violations.append(
                    f"{a['name']}: {k} worse by {change:.2f} "
                    f"({a['timing'][k]:.2f} to {b['timing'][k]:.2f}, limit {limits['case'][k]})"
                )
        violations += [
            f"{a['name']}: audio {k} rose from {a['audio'][k]} to {b['audio'][k]}"
            for k in AUDIO
            if b["audio"][k] > a["audio"][k]
        ]
    for arena, us in before["load_us"].items():
        change = worse("load", us, after["load_us"][arena])
        changes.setdefault("load", []).append(change)
        if change > limits["case"]["load"]:
            violations.append(
                f"Arena {arena}: load time rose {change:.0%}, limit {limits['case']['load']:.0%}"
            )
    for k, values in changes.items():
        if (change := fmean(values)) > limits["suite"][k]:
            violations.append(
                f"All cases: mean {k} worse by {change:.2f}, limit {limits['suite'][k]}"
            )
    return dict(
        gameplay=gameplay,
        violations=violations,
        mean_change={k: round(fmean(v), 4) for k, v in changes.items()},
    )


def passed(result, accept, layouts):
    """Print what failed and apply a written reason for slower timing."""
    if accept is not None and not accept.strip():
        raise ValueError("Give a written reason")
    for line in result["gameplay"] + result["violations"]:
        print(line, file=sys.stderr)
    if result["violations"] and layouts < LAYOUTS:
        print(
            f"Measured {layouts} of {LAYOUTS} layouts, so layout alone can exceed the limits.",
            file=sys.stderr,
        )
    if result["violations"] and accept:
        print(f"Slower timing accepted: {accept}")
    return not result["gameplay"] and (not result["violations"] or bool(accept))
