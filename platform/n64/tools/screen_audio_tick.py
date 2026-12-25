#!/usr/bin/env python3
"""Screen matched Ares audio trials before spending physical hardware time."""

import argparse, json, re, struct
from pathlib import Path
from build_background_unpack_trial import ident


def sections(path):
    b = path.read_bytes()
    assert b[:6] == b"\x7fELF\x01\x02"
    h = struct.unpack_from(">HHIIIIIHHHHHH", b, 16)
    off, size, count, strings = h[5], h[10], h[11], h[12]
    ss = [struct.unpack_from(">IIIIIIIIII", b, off + i * size) for i in range(count)]
    st = ss[strings]
    names = b[st[4] : st[4] + st[5]]
    return {
        names[s[0] :].split(b"\0", 1)[0].decode(): (
            s[3],
            s[5],
            b"" if s[1] == 8 else b[s[4] : s[4] + s[5]],
        )
        for s in ss
        if s[2] & 2
    }


def read(prepared):
    gate = prepared / "evidence/ares-1/acceptance.json"
    r = json.loads(gate.read_text())
    assert r["passed"] and r["Ares_only"] and r["ROM"] == ident(prepared / "ki-perf.z64")
    log = prepared / "evidence/ares-1/build/n64/audio-combo-ares.log"
    text = log.read_text().split("CB_AUDIO_BEGIN ", 1)[1].split("CB_COMPLETE ", 1)[0]
    rows = [
        {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", line)}
        for line in text.splitlines()
        if line.startswith("COPY_TIMING ")
    ]
    assert rows and rows[0]["tick"] == 0 and rows[-1]["tick"] == 600
    a, b = rows[0], rows[-1]
    assert b["tick_calls"] - a["tick_calls"] == 600
    assert len({x["mode"] for x in rows}) == 1 and len({x["ticks_per_second"] for x in rows}) == 1
    for key in ("tick_ticks", "pump_ticks", "outside_ticks", "tick_calls", "pump_calls"):
        assert all(y[key] >= x[key] for x, y in zip(rows, rows[1:]))
    delta = {
        k: b[k] - a[k]
        for k in ("tick_ticks", "pump_ticks", "outside_ticks", "tick_calls", "pump_calls")
    }
    factor = 1e6 / a["ticks_per_second"] / 600
    metrics = dict(
        total_audio_us_per_tick=(delta["tick_ticks"] + delta["outside_ticks"]) * factor,
        pump_us_per_tick=delta["pump_ticks"] * factor,
        outside_pump_us_per_tick=delta["outside_ticks"] * factor,
        **delta,
    )
    return (
        r,
        metrics,
        dict(acceptance=dict(path=str(gate), **ident(gate)), log=dict(path=str(log), **ident(log))),
    )


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--control", type=Path, required=True)
    p.add_argument("--candidate", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--min-saving-us-per-tick", type=float, default=100)
    p.add_argument("--allow-quality-change", action="store_true")
    p.add_argument("--include-event-handling", action="store_true")
    a = p.parse_args()
    control, candidate = a.control.resolve(), a.candidate.resolve()
    c, cm, cp = read(control)
    t, tm, tp = read(candidate)
    cs = (c.get("audio_quality") or {}).get("dac_stride", 1)
    ts = (t.get("audio_quality") or {}).get("dac_stride", 1)
    if cs != ts:
        assert (
            a.allow_quality_change
            and t.get("audio_dac")
            and t["audio_quality"]["lossy_authorized"] is True
        )
    for key in ("states", "contacts", "sound_states", "game_audio_events", "effective_policy"):
        assert c[key] == t[key], key
    assert abs(c["game_sample_delta"] * cs - t["game_sample_delta"] * ts) < max(cs, ts), (
        "Output duration"
    )
    for epoch in ("audio_begin", "fixed_tick_audio"):
        for key in ("samples", "events", "pcm_fnv", "source_silent"):
            if key == "samples" and cs != ts:
                assert abs(int(c[epoch][key]) * cs - int(t[epoch][key]) * ts) < max(cs, ts), (
                    "Virtual sample clock"
                )
                continue
            if a.allow_quality_change and key == "pcm_fnv":
                assert t.get("audio_quality", {}).get("lossy_authorized") is True
                continue
            assert c[epoch][key] == t[epoch][key], (epoch, key)
    assert cm["pump_calls"] == tm["pump_calls"], "Different output work"
    s1, s2 = sections(control / "ki-perf.elf"), sections(candidate / "ki-perf.elf")
    assert s1.keys() == s2.keys()
    diff = []
    for name in s1:
        x, y = s1[name], s2[name]
        assert x[:2] == y[:2], ("layout", name)
        diff.extend((name, x[0] + i, u, v) for i, (u, v) in enumerate(zip(x[2], y[2])) if u != v)
    assert len(diff) == 1 and diff[0][0] == ".sdata", diff
    metric = "total_audio_us_per_tick"
    if a.include_event_handling:
        calls = []
        for r, m in ((c, cm), (t, tm)):
            rr = r["audio_event_timing"]
            x, y = rr[0], rr[-1]
            assert x["tick"] == "0" and y["tick"] == "600"
            assert all(
                z["includes_mapping_send_log"] == "1"
                and z["ticks_per_second"] == x["ticks_per_second"]
                for z in rr
            )
            calls.append(int(y["calls"]) - int(x["calls"]))
            m["event_calls"] = calls[-1]
            m["event_us_per_tick"] = (
                (int(y["ticks"]) - int(x["ticks"])) * 1e6 / int(x["ticks_per_second"]) / 600
            )
            m["complete_audio_path_us_per_tick"] = (
                m["total_audio_us_per_tick"] + m["event_us_per_tick"]
            )
        assert calls[0] == calls[1] > 0, "Matched event handling work"
        metric = "complete_audio_path_us_per_tick"
    saving = cm[metric] - tm[metric]
    result = dict(
        correctness_passed=True,
        layout_only_difference=diff,
        qualifying_metric=metric,
        control=cm,
        candidate=tm,
        saving_us_per_tick=saving,
        saving_percent=100 * saving / cm[metric],
        minimum_saving_us_per_tick=a.min_saving_us_per_tick,
        recommend_hardware=saving >= a.min_saving_us_per_tick,
        evidence=dict(control=cp, candidate=tp),
        limits="Ares inclusive emulated wall timing, not exclusive CPU cycles or physical FPS. Complete tick includes its output pump; only outside-pump work is added. Optional complete-path metric additionally includes disjoint event mapping/send/log calls. Deferred log transmission after the measurement endpoint is excluded, not eliminated. Threshold is an experiment scheduling filter, not an acceptance claim.",
    )
    if a.allow_quality_change:
        result.update(PCM_exact=False, quality_tradeoff=t["audio_quality"])
    a.output.parent.mkdir(parents=True, exist_ok=True)
    assert not a.output.exists()
    a.output.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
