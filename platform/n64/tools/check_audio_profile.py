#!/usr/bin/env python3
"""Validate private audio attribution logs and normalize inclusive wall scopes per tick."""

import argparse, json, re, subprocess
from pathlib import Path
from n64_sdk import N64_GCCPREFIX


def record(line):
    out = {}
    for token in line.split()[1:]:
        if "=" not in token:
            continue
        k, v = token.split("=", 1)
        try:
            out[k] = int(v)
        except ValueError:
            out[k] = v
    return out


def analyze(text):
    lines = text.splitlines()
    schemas = [record(x) for x in lines if x.startswith("AP_SCHEMA ")]
    assert len(schemas) == 1, ("AP_SCHEMA count", len(schemas))
    schema = schemas[0]
    phases = {}
    for l in lines:
        if l.startswith("AP_BUCKET "):
            r = record(l)
            assert r["phase"] not in phases
            phases[r["phase"]] = {"audio_ticks": r["audio_ticks"], "scopes": {}, "counts": {}}
        elif l.startswith("AP_SCOPE "):
            r = record(l)
            d = phases[r["phase"]]["scopes"]
            assert r["name"] not in d
            d[r["name"]] = r
        elif l.startswith("AP_COUNT "):
            r = record(l)
            d = phases[r["phase"]]["counts"]
            assert r["name"] not in d
            d[r["name"]] = r["value"]
    assert phases, "No AP_BUCKET records"
    frequency = schema["ticks_per_second"]
    assert frequency > 0
    # Only valid inclusive child inequalities. pump can occur outside tick or
    # nested in backpressure. SDK wait scopes can nest and must not be summed.
    child_checks = {
        "tick": ["backpressure", "sample_loop"],
        "sample_loop": ["window"],
        "window": ["control_pre", "normalize", "route_all", "transform", "control_post"],
        "route_all": ["voice_route", "native_decode"],
        "transform": ["native_math", "finish", "overlap"],
        "native_math": ["ifft"],
        "ifft": ["ifft_wait"],
        "finish": ["mixer_poll", "reconstruct"],
        "mixer_poll": ["mixer_sync", "samplebuffer_wait", "pi_wait"],
    }
    sequential = [
        ("window", ["control_pre", "normalize", "route_all", "transform", "control_post"]),
        ("route_all", ["voice_route", "native_decode"]),
        ("transform", ["native_math", "finish", "overlap"]),
        ("finish", ["mixer_poll", "reconstruct"]),
    ]
    for name, p in phases.items():
        n = p["audio_ticks"]
        assert n > 0
        s = p["scopes"]
        c = p["counts"]
        assert s["tick"]["calls"] == n, (name, "tick calls", s["tick"]["calls"], n)
        assert c["selected"] + c["fallback"] == s["voice_route"]["calls"], (name, "admissions")
        assert c["selected"] == c["active_voices"], (name, "selected/active")
        assert s["window"]["calls"] == s["finish"]["calls"] == s["transform"]["calls"], (
            name,
            "window scope counts",
        )
        for parent, children in child_checks.items():
            for child in children:
                assert s[child]["ticks"] <= s[parent]["ticks"], (
                    name,
                    parent,
                    child,
                    s[parent]["ticks"],
                    s[child]["ticks"],
                )
        for parent, children in sequential:
            assert sum(s[k]["ticks"] for k in children) <= s[parent]["ticks"], (
                name,
                "sequential",
                parent,
            )
        for key, v in s.items():
            v["wall_us_per_audio_tick"] = v["ticks"] * 1000000 / frequency / n
            v["wall_us_per_call"] = (
                v["ticks"] * 1000000 / frequency / v["calls"] if v["calls"] else None
            )
            assert abs(v["us"] - v["ticks"] * 1000000 / frequency) < 1.001, (
                name,
                key,
                "conversion",
            )
        p["samples_per_audio_tick"] = c["samples"] / n
        p["windows_per_audio_tick"] = s["window"]["calls"] / n
        p["selected_voices_per_window"] = (
            c["selected"] / s["window"]["calls"] if s["window"]["calls"] else None
        )
        # This wall residual includes CPU setup, file/cache work and any waits not
        # separately bracketed. It is never called exclusive CPU or RSP decode time.
        p["mixer_poll_minus_final_sync_us_per_tick"] = (
            (s["mixer_poll"]["ticks"] - s["mixer_sync"]["ticks"]) * 1000000 / frequency / n
        )
    total = {
        k: sum(p["counts"][k] for p in phases.values())
        for k in next(iter(phases.values()))["counts"]
    }
    total["audio_ticks"] = sum(p["audio_ticks"] for p in phases.values())
    total["windows"] = sum(p["scopes"]["window"]["calls"] for p in phases.values())
    begin = next(i for i, l in enumerate(lines) if l.startswith("CB_AUDIO_BEGIN "))
    end = next(i for i, l in enumerate(lines) if l.startswith("AP_SCHEMA "))

    def epoch(kind):
        reports = [
            (i, record(l))
            for i, l in enumerate(lines)
            if l.startswith(kind + " ") and begin < i < end
        ]
        assert len(reports) >= 2, (kind, "need actual begin and tick600 end epoch reports")
        return reports[0][1], reports[-1][1]

    audio0, audio1 = epoch("AUDIO")
    vad0, vad1 = epoch("VADPCM")
    assert audio1["tick"] == 600 and vad1["tick"] == 600
    assert total["samples"] == audio1["samples"] - audio0["samples"], (
        "sample epoch",
        total["samples"],
        audio1["samples"] - audio0["samples"],
    )
    for counter, field in [
        ("selected", "selected_frames"),
        ("fallback", "fallback_frames"),
        ("windows", "windows"),
        ("voice_start", "starts"),
    ]:
        assert total[counter] == vad1[field] - vad0[field], (
            counter,
            total[counter],
            vad1[field] - vad0[field],
        )
    return {
        "passed": True,
        "schema": schema,
        "totals": total,
        "audio_epoch_samples": audio1["samples"] - audio0["samples"],
        "phases": phases,
        "limits": "Inclusive wall timing with observer overhead. Pump/ROM callbacks may run outside tick/window and are attributed to the next marked tick. SDK wait scopes may nest. No physical audio/performance credit or exclusive CPU/RSP decode attribution.",
    }


def audit_wrappers(elf, objdump):
    text = subprocess.check_output([str(objdump), "-d", str(elf)], text=True)
    calls = {}
    fn = "?"
    targets = ["rspq_highpri_sync", "samplebuffer_dma_wait", "dma_wait_finished"]
    for line in text.splitlines():
        m = re.match(r"[0-9a-f]+ <(.+)>:", line)
        if m:
            fn = m[1]
        m = re.search(r"\b(?:jal|j|bal)\s+[0-9a-f]+ <([^>]+)>", line)
        if m and m[1] in targets + ["__wrap_" + k for k in targets]:
            calls.setdefault(m[1], []).append({"from": fn, "instruction": line.strip()})
    for target in targets:
        assert calls.get("__wrap_" + target), ("missing linked wrapper calls", target)
        assert calls.get(target) and all(x["from"] == "__wrap_" + target for x in calls[target]), (
            "direct real-call bypass",
            target,
        )
    assert sum(x["from"] == "mixer_poll" for x in calls["__wrap_rspq_highpri_sync"]) == 2, (
        "Expected two synchronous mixer_poll callsites"
    )
    return {
        "passed": True,
        "scope": "Static direct-call/tail-call relocation audit; indirect calls are not proven absent. Runtime call counts are in AP_SCOPE.",
        "callsite_counts": {k: len(v) for k, v in calls.items()},
        "calls": calls,
    }


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("log", type=Path)
    p.add_argument("--output", type=Path)
    p.add_argument("--elf", type=Path)
    p.add_argument("--objdump", type=Path, default=N64_GCCPREFIX / "bin/mips64-elf-objdump")
    a = p.parse_args()
    result = analyze(a.log.read_text())
    if a.elf:
        result["wrapper_audit"] = audit_wrappers(a.elf, a.objdump)
    encoded = json.dumps(result, indent=2) + "\n"
    if a.output:
        a.output.write_text(encoded)
    print(
        json.dumps(
            {
                "passed": result["passed"],
                "totals": result["totals"],
                "output": str(a.output) if a.output else None,
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
