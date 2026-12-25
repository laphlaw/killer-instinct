#!/usr/bin/env python3
"""Verify actual eight-hit combo and report aligned render windows; no fidelity claim."""

import argparse, json
from pathlib import Path
from check_cumulative_stack_benchmark import rows, ident, same


def analyze(prepared, log):
    meta = json.loads((prepared / "build.json").read_text())
    same(ident(prepared / "ki-perf.z64"), meta["ROM"], "ROM identity")
    for path, pin in meta["pins"].items():
        same(ident(Path(path)), pin, "pin " + path)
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
    fixture_path = (
        Path(__file__).resolve().parents[3] / "tests/fixtures/original-ai-fulgore-combo.json"
    )
    fixture = json.loads(fixture_path.read_text())["expected"]
    matches = [r for r in rows(text, "UI_MATCH") if r["character1"] == "1"]
    assert len(matches) == 1
    match = matches[0]
    for k, v in {
        "character1": "1",
        "character2": "6",
        "stage": "3",
        "cpu_mask": "0" if meta.get("two_player") else "2",
    }.items():
        same(match[k], v, "controlled match " + k)
    contacts = rows(text, "COMBO_RESULT")
    end = next(r for r in contacts if r["tick"] == "482")
    cc = [r for r in contacts if int(r["tick"]) < 482]
    same(
        [int(r["tick"]) for r in cc],
        [i - 318 + 1 for i in fixture["contact_input_indices_zero_based"]],
        "all contact ticks",
    )
    same([int(r["action1"]) for r in cc], fixture["contact_actions"], "contact actions")
    for k, v in {
        "hits1": 8,
        "hits2": 0,
        "life1": 30720,
        "life2": 17920,
        "score1": 22000,
        "error1": 0,
        "error2": 0,
        "effects_error": 0,
    }.items():
        same(int(end[k]), v, "fixture end " + k)
    complete = rows(text, "CB_COMPLETE")
    assert len(complete) == 1
    complete = complete[0]
    same(complete["tick"], "600", "observation end")
    assert all(int(complete[k]) == 0 for k in ("errors1", "errors2", "effects_error"))
    frames = rows(text, "CB_FRAME")
    assert (
        len(frames) > 100
        and min(int(r["tick"]) for r in frames) <= 120
        and max(int(r["tick"]) for r in frames) >= 590
    )
    for r in frames:
        assert all(int(r[k]) == 0 for k in ("errors1", "errors2", "effects_error"))
        assert (
            r["stage"] == "3"
            and r["mode"] == ("1" if meta.get("two_player") else "0")
            and r["cpu_mask"] == ("0" if meta.get("two_player") else "2")
        )
    # interval_us at the next frame start measures the preceding rendered frame.
    aligned = []
    for r, n in zip(frames, frames[1:]):
        if int(n["frame"]) == int(r["frame"]) + 1:
            r = dict(r)
            r["delivered_interval_us"] = n["interval_us"]
            aligned.append(r)
    assert all(int(r["frame"]) + 1 == int(n["frame"]) for r, n in zip(frames, frames[1:]))
    assert any(int(r["count1"]) == 8 and 106 <= int(r["timer1"]) < 160 for r in frames), (
        "Real flying announcement state absent"
    )
    if any(r["text_on"] == "1" for r in frames):
        assert any(int(r["flying1"]) == 1 for r in frames), "Requested flying path absent"
    # Same semantic windows also classify a HUD-OFF control; visible eligibility alone would not.
    groups = [
        ("approach", lambda r: 120 <= int(r["tick"]) < 190),
        ("hit_sequence", lambda r: 190 <= int(r["tick"]) <= 290),
        ("settling", lambda r: 291 <= int(r["tick"]) <= 335),
        ("flying_announcement", lambda r: int(r["count1"]) == 8 and 106 <= int(r["timer1"]) < 160),
        ("rating_and_count", lambda r: int(r["count1"]) == 8 and 48 < int(r["timer1"]) < 106),
        ("clean_tail", lambda r: 447 <= int(r["tick"]) <= 482),
    ]
    summary = []
    for name, predicate in groups:
        rr = [r for r in aligned if predicate(r)]
        assert rr, name
        metrics = {
            k: sum(int(r[k]) for r in rr) / len(rr)
            for k in (
                "hud_us",
                "sprite_us",
                "draw_us",
                "cpu_us",
                "prepare_us",
                "acquire_us",
                "total_us",
                "delivered_interval_us",
            )
        }
        intervals = sorted(int(r["delivered_interval_us"]) for r in rr)
        summary.append(
            {
                "window": name,
                "rendered_frames": len(rr),
                "first_tick": min(int(r["tick"]) for r in rr),
                "last_tick": max(int(r["tick"]) for r in rr),
                "mean_us": metrics,
                "rendered_FPS": 1e6 / metrics["delivered_interval_us"],
                "p95_interval_us": intervals[(len(intervals) * 95 + 99) // 100 - 1],
                "max_hud_frame": max(rr, key=lambda r: int(r["hud_us"])),
                "max_render_frame": max(rr, key=lambda r: int(r["total_us"])),
            }
        )
    audio = None
    pending = False
    for line in text.splitlines():
        if line.startswith("CB_AUDIO "):
            pending = True
        elif pending and line.startswith("AUDIO "):
            audio = rows(line, "AUDIO")[0]
            pending = False
    assert audio is not None and audio["tick"] == "600" and audio["started"] == "1"
    assert all(audio[k] == "0" for k in ("missing", "gaps", "cache_errors"))
    return {
        "passed": True,
        "Ares_only": True,
        "ROM": meta["ROM"],
        "log": ident(log),
        "fixture": ident(fixture_path),
        "match": match,
        "contacts": contacts,
        "complete": complete,
        "fixed_tick_audio": audio,
        "frames": frames,
        "summary": summary,
        "states": rows(text, "CB_STATE"),
        "blood": rows(text, "CB_BLOOD"),
        "limits": "One input-only normal-flow combo. Contact oracle ends at482; recovered CPU remains live afterward. Per-frame diagnostics add overhead. Windows use next frame interval, not current interval. Nested scope wall times must not be summed as a CPU cycle budget. No physical or whole-game acceptance; audio epoch must be compared with actual resets.",
    }


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--prepared", type=Path, required=True)
    p.add_argument("--log", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    result = analyze(a.prepared.resolve(), a.log.resolve())
    a.output.write_text(json.dumps(result, indent=2) + "\n")
    print(
        json.dumps(
            [
                {
                    k: r[k]
                    for k in (
                        "window",
                        "rendered_frames",
                        "rendered_FPS",
                        "p95_interval_us",
                        "mean_us",
                    )
                }
                for r in result["summary"]
            ],
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
