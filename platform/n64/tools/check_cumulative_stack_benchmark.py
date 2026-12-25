#!/usr/bin/env python3
"""Read-only281 per-role and cumulative historical/normalized/current qualification."""

import argparse, hashlib, json, re, shlex
from pathlib import Path

ROLES = ("129-historical", "129-normalized", "278-current")
EXTRAS = {"31f52a", "607e14", "60000e", "62b560"}


def fields(s):
    return dict(re.findall(r"(\w+)=([^\s]+)", s))


def rows(text, tag):
    return [fields(l) for l in text.splitlines() if l.startswith(tag + " ")]


def key(r):
    return int(r["pass"]), int(r["case"])


def ident(p):
    return dict(bytes=p.stat().st_size, sha256=hashlib.sha256(p.read_bytes()).hexdigest())


def same(a, b, what):
    assert a == b, (what, a, b)


def table(text, tag, expected):
    out = {}
    for r in rows(text, tag):
        k = key(r)
        assert k not in out, (tag, k, "duplicate")
        out[k] = r
    same(set(out), expected, tag + " cases")
    return out


def capture(text, expected):
    states = {}
    audio = {}
    vadpcm = {}
    events = {}
    starts = {}
    resets = {}
    active = pending = None
    lastv = None
    for line in text.splitlines():
        r = fields(line)
        if line.startswith("WB_MODE "):
            active = key(r)
            events[active] = []
            starts[active] = []
            resets[active] = []
        elif line.startswith("AP_STATE "):
            k = key(r) + (int(r["tick"]),)
            assert k not in states
            states[k] = r["digest"]
        elif line.startswith("AUDIO_RESET ") and active is not None:
            resets[active].append(r)
        elif line.startswith("AUDIO_EVENT ") and active is not None:
            events[active].append(
                {
                    f: r[f]
                    for f in (
                        "tick",
                        "source",
                        "character",
                        "side",
                        "direct",
                        "value",
                        "command",
                        "choices",
                    )
                }
            )
        elif line.startswith("VADPCM_START ") and active is not None:
            starts[active].append(r)
        elif line.startswith("VADPCM "):
            lastv = r
        elif line.startswith("WB_AUDIO "):
            assert active == key(r) and pending is None and active not in audio
            assert r["tick"] == "600"
            pending = active
        elif line.startswith("AUDIO frame=") and pending is not None:
            assert r["tick"] == "600" and lastv is not None and lastv["tick"] == "600"
            audio[pending] = r
            vadpcm[pending] = lastv
            pending = None
        elif line.startswith("WB_FIGHT "):
            assert pending is None and active == key(r)
            active = None
    same(set(audio), expected, "fixed600 audio")
    same(set(events), expected, "event intervals")
    same(set(vadpcm), expected, "VADPCM intervals")
    same(
        set(states),
        {(p, c, t) for p, c in expected for t in range(60, 601, 60)},
        "selected state coverage",
    )
    return states, audio, vadpcm, events, starts, resets


def validate_role(prepared, role, log, qa_path):
    build = json.loads((prepared / "build.json").read_text())
    same(build["role"], role, "build role")
    assert role in ROLES
    nc = 6 if role == "278-current" else 4
    expected = {(p, c) for p in range(2) for c in range(nc)}
    same(build["cases"], nc, "build cases")
    same(build["passes"], 2, "build passes")
    rom = prepared / "ki-perf.z64"
    same(ident(rom), build["ROM"], "frozen ROM identity")
    pin_records = {}
    for path, pin in build["pins"].items():
        p = Path(path)
        same(ident(p), pin, "inherited pin " + path)
        pin_records[path] = {"path": path, **pin}
    recipe = (prepared / "Makefile").read_text()
    link = next(l for l in recipe.splitlines() if l.startswith("ki-perf.elf:"))
    linked = [(prepared / x).resolve() for x in shlex.split(link.split(":", 1)[1])]
    pin_records = {p.name: {"path": str(p), **ident(p)} for p in linked}
    qa = json.loads(qa_path.read_text())
    assert qa["passed"]
    assert isinstance(qa["physical_hardware"], bool)
    same(qa["sha256"], build["ROM"]["sha256"], "standard QA ROM")
    text = log.read_text()
    assert not any(
        t in text
        for t in (
            "ASSERTION FAILED:",
            "CPU EXCEPTION",
            "AUDIO_GAP ",
            "AUDIO_MISSING ",
            "freezeUnmapped",
        )
    )
    end = rows(text, "AP_COMPLETE")
    assert (
        len(end) == 1
        and int(end[0]["cases"]) == nc
        and end[0]["passes"] == "2"
        and end[0]["selected_state_mismatches"] == "0"
    )
    begins, modes, fights, results = [
        table(text, t, expected) for t in ("AP_BEGIN", "WB_MODE", "WB_FIGHT", "AP_RESULT")
    ]
    states, audio, vadpcm, events, starts, resets = capture(text, expected)
    qa_states = {
        (int(r["pass"]), int(r["case"]), int(r["tick"])): r["digest"] for r in qa["states"]
    }
    same(states, qa_states, "standard QA states")
    same(len(qa["results"]), nc * 2, "standard QA results")
    bins = rows(text, "AP_BIN")
    details = []
    canonical = {}
    lifetime = {x: 0 for x in ("gather", "full", "direct", "replayed")}
    deltas = {}
    for k in sorted(expected):
        deltas[k] = {}
        for field in lifetime:
            value = int(fights[k][field])
            assert value >= lifetime[field], ("lifetime counter decreased", k, field)
            deltas[k][field] = value - lifetime[field]
            lifetime[field] = value
    for p, c in sorted(expected):
        k = (p, c)
        script = c >= 2
        workload = "script" if script else "cpu"
        canonical_case = 2 if script else 0
        reference = (0, canonical_case)
        b = begins[k]
        m = modes[k]
        f = fights[k]
        r = results[k]
        a = audio[k]
        v = vadpcm[k]
        cur = role == "278-current"
        fast = (1 if c >= 4 else p ^ (c & 1)) if cur else 0
        glow = int(not (p ^ (c & 1))) if cur and c >= 4 else 1
        for record in (m, f):
            same(record["role"], role, "WB role")
            same(record["workload"], workload, "workload")
            same(int(record["requested_fast"]), fast, "requested FAST")
            same(int(record["requested_glow"]), glow, "requested glow")
            same(int(record["supported"]), int(cur), "runtime option capability")
        same(m["audio_enabled"], "1", "sound enabled")
        same(m["camera_frozen"], "0", "camera enabled")
        same(b["workload"], workload, "AP workload")
        same(b["audio_scope"], "normal_sfx" if script else "attract_music", "audio scope")
        same(b["recovered_cpu_mask"], "0" if script else "3", "CPU mask")
        same(b["source_schedule_qualified"], "0", "original schedule scope")
        same(b["stage"], "3", "stage")
        same(b["p1"], "6" if script else "0", "P1")
        same(b["p2"], "3" if script else "1", "P2")
        same(b["seed"], "13", "seed")
        same(b["resolution"], "320x240", "full resolution")
        same(b["first"], "60", "AP nominal window start")
        same(b["last"], "600", "AP window end")
        same(f["arena"], "3", "actual arena")
        same(f["decoded_bytes"], "2342864", "actual bank bytes")
        same(f["snapshot"], "1", "fixed600 audio snapshot")
        same(
            (int(f["qcf1"]), int(f["qcf2"])),
            (4, 3) if script else (0, 0),
            "input-only QCF coverage",
        )
        assert (
            r["last"] == "600"
            and r["errors"] == "0"
            and int(r["frames"]) > 0
            and int(r["elapsed_us"]) > 0
        )
        assert 60 <= int(r["first"]) <= 600 and int(r["changed_frames"]) > 0
        if script:
            assert int(f["glac_calls"]) > 0 and f["glac_group"] == "99"
        if int(f["jago96_calls"]):
            same(f["jago_group"], "88", "admitted Jago group")
        else:
            same(f["jago_group"], "0", "honest unexercised Jago metadata")
        if cur:
            same(f["fast_active"], str(fast), "actual sampler")
            same(f["available"], "1", "actual bank admission")
            same(f["fingerprint"], "180dcf49", "canonical live bank")
            assert deltas[k]["gather" if fast else "full"] > 0, (
                "requested decode path unexercised",
                k,
                deltas[k],
            )
            same(f["glow_on"], str(glow), "actual glow")
            same(f["ambient_half"], "0", "full ambient density")
            assert int(f["decodes"]) > 0
            eligible, drawn, skipped = [
                int(f[x]) for x in ("glow_eligible", "glow_drawn", "glow_skipped")
            ]
            same(eligible, drawn + skipped, "actual glow accounting")
            same(skipped, 0 if glow else eligible, "glow policy")
            same(drawn, eligible if glow else 0, "glow policy drawn")
            if script:
                assert eligible > 0 and int(f["ordinary_body"]) > 0 and int(f["type1_retained"]) > 0
        else:
            for field in (
                "fast_active",
                "available",
                "gather",
                "full",
                "direct",
                "replayed",
                "glow_eligible",
                "glow_drawn",
                "glow_skipped",
                "ordinary_body",
                "type1_retained",
            ):
                same(f[field], "0", "unsupported old telemetry " + field)
        # Equal fixed-tick gameplay/input schedule across modes, duplicate cases and repeat passes.
        for t in range(60, 601, 60):
            same(states[(p, c, t)], states[reference + (t,)], f"{role} state{p, c, t}")
        same(r["state_digest"], results[reference]["state_digest"], "whole selected digest repeat")
        same(a["samples"], "317860", "fixed600 NTSC cadence")
        same(int(a["events"]), len(events[k]), "mapped event count")
        same(a["missing"], "0", "missing cues")
        same(a["gaps"], "0", "generated audio gap")
        same(a["cache_errors"], "0", "ROM cache errors")
        assert int(a["started"]) == 1
        same(events[k], events[reference], "event sequence within role")
        same(a["samples"], audio[reference]["samples"], "sample repeat")
        same(a["pcm_fnv"], audio[reference]["pcm_fnv"], "PCM repeat across modes")
        same(a["source_silent"], audio[reference]["source_silent"], "source-silent repeat")
        same(v["windows"], vadpcm[reference]["windows"], "DCS window cadence")
        same(v["mixed_rails"], vadpcm[reference]["mixed_rails"], "mixer rails repeat")
        same(v["output_clamps"], vadpcm[reference]["output_clamps"], "output clamps repeat")
        assert len(resets[k]) == 1
        reset = resets[k][0]
        reset_sem = {
            x: reset[x]
            for x in (
                "command",
                "source_rate",
                "requested_rate",
                "reported_rate",
                "dac_clock",
                "dac_divisor",
                "buffer_samples",
                "buffers",
                "prebuffer_samples",
                "pacing",
            )
        }
        same(reset_sem, {x: resets[reference][0][x] for x in reset_sem}, "audio reset repeat")
        if not script:
            same(a["events"], "0", "attract music-only scope")
        if not script:
            assert int(r["background_moves"]) > 0, ("CPU camera movement unexercised", k)
        change = [x for x in bins if key(x) == k and x["kind"] == "background_change"]
        assert len(change) == 3 and sum(int(x["frames"]) for x in change) == int(r["frames"])
        total = [x for x in bins if key(x) == k and x["kind"] == "total"]
        assert len(total) == 1 and total[0]["frames"] == r["frames"]
        details.append(
            dict(
                pass_index=p,
                case=c,
                workload=workload,
                fast=fast,
                glow=glow,
                FPS=int(r["frames"]) * 1e6 / int(r["elapsed_us"]),
                frames=int(r["frames"]),
                elapsed_us=int(r["elapsed_us"]),
                first_observed_tick=int(r["first"]),
                last_tick=600,
                p95_upper_us=int(r["p95_upper_us"]),
                p95_overflow=int(r["p95_overflow"]),
                max_us=int(r["max_us"]),
                changed_frames=int(r["changed_frames"]),
                background_moves=int(r["background_moves"]),
                actual_glow_status=("covered" if int(f["glow_eligible"]) else "UNEXERCISED")
                if cur
                else "UNAVAILABLE old observer",
                source_attempts=dict(Glacius=int(f["glac_calls"]), Jago=int(f["jago96_calls"])),
                runtime=f,
                lifetime_counter_deltas=deltas[k],
                camera_coverage="covered" if int(r["background_moves"]) > 0 else "UNEXERCISED",
                Jago_fireball_coverage="covered"
                if int(f["jago96_calls"]) > 0
                else "UNEXERCISED (QCF attempts do not prove spawned projectile)",
                audio=a,
                vadpcm=v,
                metrics=total[0],
                background_bins=change,
            )
        )
        if p == 0 and c == canonical_case:
            canonical[workload] = dict(
                states={str(t): states[(p, c, t)] for t in range(60, 601, 60)},
                state_digest=r["state_digest"],
                events=events[k],
                audio=a,
                vadpcm=v,
                starts=starts[k],
                reset=reset_sem,
            )
    config = []
    for w, fast, glow in sorted({(x["workload"], x["fast"], x["glow"]) for x in details}):
        rr = [x for x in details if (x["workload"], x["fast"], x["glow"]) == (w, fast, glow)]
        n = sum(x["frames"] for x in rr)
        us = sum(x["elapsed_us"] for x in rr)
        config.append(
            dict(
                workload=w,
                fast=fast,
                glow=glow,
                runs=len(rr),
                pooled_FPS=n * 1e6 / us,
                mean_FPS=sum(x["FPS"] for x in rr) / len(rr),
                individual_FPS=[x["FPS"] for x in rr],
                p95_upper_us=[x["p95_upper_us"] for x in rr],
                max_us=[x["max_us"] for x in rr],
                frames=n,
                elapsed_us=us,
            )
        )
    return dict(
        passed=True,
        role=role,
        physical_hardware=qa["physical_hardware"],
        ROM=build["ROM"],
        input_pins={
            str(log): ident(log),
            str(qa_path): ident(qa_path),
            str(prepared / "build.json"): ident(prepared / "build.json"),
        },
        owner_pins=pin_records,
        normalization=build["normalization"],
        historical_defect=build["historical_defect"],
        cases=nc * 2,
        selected_states=len(states),
        canonical=canonical,
        configurations=config,
        cases_detail=details,
        projectile_scope="Glacius99 fireballs against Jago; Jago QCF attempts recorded but actual Jago96 coverage may be unexercised, never borrowed from attempts",
        window="AP nominal60..600; exact audio600ticks; firstobservedrenderreportedseparately",
        limits="Common diagnostic main/current simulation with archived/current renderer/audio owners, not a replay of completehistoricalgame. CPUattract music-only/scheduleunqualified; scriptsnormalSFX. FAST/glowOFF intentionalvisualpolicies, separateconfigurations. Fullcase audio decoder/mix times are nestedwall scopes; do notsum ornormalizebyAPframes. GeneratedPCMchecksnotDAC/listening/physicalacceptance.",
    )


def combine(paths):
    inputs = {}
    for p in paths:
        d = json.loads(p.read_text())
        assert d["passed"]
        assert d["role"] not in inputs
        inputs[d["role"]] = d
    same(set(inputs), set(ROLES), "all three roles")
    hist = inputs[ROLES[0]]
    checks = []
    for role, d in inputs.items():
        for workload in ("cpu", "script"):
            ref = hist["canonical"][workload]
            a = d["canonical"][workload]
            same(a["states"], ref["states"], "cross-role selectedstates " + role + workload)
            same(a["state_digest"], ref["state_digest"], "crossrole state digest")
            same(a["events"], ref["events"], "crossrole semantic events")
            same(a["reset"], ref["reset"], "crossrole source/DAC reset")
            for field in ("samples", "events", "missing", "source_silent"):
                same(a["audio"][field], ref["audio"][field], "crossrole audio " + field)
            same(a["vadpcm"]["windows"], ref["vadpcm"]["windows"], "crossrole DCS sample windows")
            extra = [r for r in a["starts"] if r["key"].lower().zfill(6) in EXTRAS]
            pcm_same = a["audio"]["pcm_fnv"] == ref["audio"]["pcm_fnv"]
            intentional = role == "278-current" and bool(extra)
            if not intentional:
                assert pcm_same, ("Unexplained cross-role PCM change", role, workload)
            checks.append(
                dict(
                    role=role,
                    workload=workload,
                    state_event_sample_equal=True,
                    PCM_identical=pcm_same,
                    approved_added_stream_starts=extra,
                    PCM_policy="added4 approved lossy stream coverage observed"
                    if intentional
                    else "unchanged streams require PCM identity",
                )
            )
    core_names = set(
        [
            "game.o",
            "combat.o",
            "simulation.o",
            "state.o",
            "animation.o",
            "effects.o",
            "arcade_ai.o",
            "commands.o",
            "DCSDecoderNative.o",
        ]
    ) | {n for n in hist["owner_pins"] if n.startswith("cpu_ai")}
    for role, d in inputs.items():
        same(d["physical_hardware"], hist["physical_hardware"], "consistent target scope")
        for name in core_names:
            assert name in hist["owner_pins"] and name in d["owner_pins"]
            same(
                d["owner_pins"][name]["sha256"],
                hist["owner_pins"][name]["sha256"],
                "shared core/AI pin " + role + " " + name,
            )
    differences = []
    for role, d in inputs.items():
        names = set(hist["owner_pins"]) | set(d["owner_pins"])
        differences.append(
            dict(
                role=role,
                changed_or_absent_owners=[
                    n
                    for n in sorted(names)
                    if hist["owner_pins"].get(n, {}).get("sha256")
                    != d["owner_pins"].get(n, {}).get("sha256")
                ],
            )
        )
    return dict(
        passed=True,
        physical_hardware=hist["physical_hardware"],
        shared_core_AI_identical=sorted(core_names),
        roles={
            r: dict(
                ROM=d["ROM"],
                normalization=d["normalization"],
                historical_defect=d["historical_defect"],
                configurations=d["configurations"],
            )
            for r, d in inputs.items()
        },
        crossrole_checks=checks,
        owner_differences=differences,
        input_pins={str(p): ident(p) for p in paths},
        limits=hist["limits"]
        + " Historical/normalized/current configurations stay separate; noaveragingFASTorGlowOFFintotheexactbaseline. PCM differences allowedonlywithobservednewstreamstarts; baseline129vsnormalizedPCMmustmatch.",
    )


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--prepared", type=Path)
    p.add_argument("--role", choices=ROLES)
    p.add_argument("--log", type=Path)
    p.add_argument("--qa", type=Path)
    p.add_argument("--combine", type=Path, nargs=3)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    if a.combine:
        d = combine(a.combine)
    else:
        assert all((a.prepared, a.role, a.log, a.qa)), (
            "Perrole requires --prepared --role --log --qa"
        )
        d = validate_role(a.prepared, a.role, a.log, a.qa)
    d["checker_sha256"] = ident(Path(__file__))["sha256"]
    a.output.write_text(json.dumps(d, indent=2) + "\n")
    print(
        json.dumps(
            {k: d[k] for k in ("passed", "role", "configurations", "crossrole_checks") if k in d},
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
