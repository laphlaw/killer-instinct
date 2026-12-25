#!/usr/bin/env python3
"""Matched TJ/Fulgore demo2 jump/contact/attack baseline for eleven flat arenas.
Fresh emulator per arena, original inputs, every compact presentation interval.
Ares emulated performance only; no physical/full-game/peak-memory acceptance.
"""

import argparse, hashlib, json, re
from pathlib import Path
from ares import Ares, ROOT
from record_demo import state, summarize

ARENAS = {
    0: "Gym",
    3: "Glacius",
    15: "Catwalk",
    10: "Temple",
    12: "Factory",
    14: "Lava",
    1: "Castle",
    11: "Statue",
    4: "Ruins",
    13: "Skull",
    2: "Street",
}
QA = None  # ares.Ares reads ARES_QA


def ident(p):
    return {"bytes": p.stat().st_size, "sha256": hashlib.sha256(p.read_bytes()).hexdigest()}


def setup(q, stage, arena_order=None):
    arena_order = list(ARENAS) if arena_order is None else list(arena_order)
    q.wait("ARCADE_BOOT ", timeout=120)

    def arena_chord(expected, cycle=False):
        q.command("input hold p1:z 600000")
        if cycle:
            q.command("input hold p1:left 600000")
        # Command-file consumption is not a game input-poll acknowledgement.
        # Hold through RESET, then require released presentation frames before
        # another Start chord so slow stages cannot swallow the release edge.
        q.command("input hold p1:start 600000")
        q.wait("RESET ", lambda s: s["stage"] == expected, timeout=120)
        q.command("input release all")
        q.command("input release all")  # waits until the preceding release is consumed
        latest = max([0] + [int(state(l)["frame"]) for l in q.lines if l.startswith("KI_PERF ")])
        q.wait(
            "KI_PERF ", lambda s: s["stage"] == expected and s["frame"] >= latest + 2, timeout=120
        )

    if stage != 3:
        arena_chord(0)
        if stage != 0:
            for current in arena_order[1:]:
                arena_chord(current, True)
                if current == stage:
                    break
    q.command("input hold p1:z 600000")
    q.command("input hold p1:right 600000")
    q.command("input press p1:r 200")
    reset = q.wait(
        "RESET ",
        lambda s: s["stage"] == stage
        and s["demo"] == 2
        and s["character1"] == 0
        and s["character2"] == 1
        and s["cpu_mask"] == s.get("original_cpu", s.get("custom_cpu")) == 0,
        timeout=120,
    )
    q.command("input release all")
    return reset


def main(catalog=None, default_stages=None, description=None, presentation_edges=False):
    catalog = ARENAS if catalog is None else catalog
    p = argparse.ArgumentParser(description=description or __doc__)
    p.add_argument("--rom", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument(
        "--stages",
        type=int,
        nargs="+",
        choices=list(catalog),
        default=list(catalog) if default_stages is None else default_stages,
    )
    p.add_argument(
        "--observer",
        action="store_true",
        help="Diagnostic instrumentation: retain observations without shipping FPS credit",
    )
    p.add_argument(
        "--reuse-capture", type=Path, help="Requalify pinned existing captures without replaying"
    )
    p.add_argument(
        "--dense",
        action="store_true",
        help="KI-only diagnostic capture; records no performance claim",
    )
    a = p.parse_args()
    rom = a.rom.resolve()
    assert rom.is_file()
    pin = ident(rom)
    o = a.output.resolve()
    o.mkdir(parents=True, exist_ok=False)
    results = []
    if a.reuse_capture:
        old_report = json.loads((a.reuse_capture / "acceptance.json").read_text())
        assert (
            old_report["ROM"] == pin
            and old_report["dense_diagnostic"] == a.dense
            and bool(old_report.get("observer_diagnostic", False)) == a.observer
        )
    for stage in a.stages:
        error = None
        reset = None
        if a.reuse_capture:
            from types import SimpleNamespace

            prior = json.loads((a.reuse_capture / f"stage-{stage}.json").read_text())
            assert prior["error"] is None
            q = SimpleNamespace(log_path=Path(prior["log"]["path"]))
            assert ident(q.log_path) == {k: prior["log"][k] for k in ["bytes", "sha256"]}
            reset = prior["reset"]
        else:
            label = o.name + "-stage" + str(stage)
            assert not (ROOT / "build/n64" / f"{label}-ares.log").exists()
            q = Ares(str(rom), label, executable=QA)
            error = None
            reset = None
            try:
                reset = setup(q, stage, catalog)
                q.wait(
                    "KI " if a.dense else "KI_PERF ",
                    lambda s: s["stage"] == stage and s["tick"] >= 1200,
                    timeout=180,
                )
            except Exception as e:
                error = repr(e)
            finally:
                q.close()
        text = q.log_path.read_text()
        prefix = "KI " if a.dense else "KI_PERF "
        rows = [state(l) for l in text.splitlines() if l.startswith(prefix)]
        rows = [s for s in rows if s["stage"] == stage and 60 <= s["tick"] <= 1200]
        edge = (
            max([4] + [int(v["tick"] - u["tick"]) for u, v in zip(rows, rows[1:])])
            if presentation_edges
            else 4
        )
        complete = bool(
            rows
            and rows[0]["tick"] <= 60 + edge
            and rows[-1]["tick"] >= 1200 - edge
            and all(
                v["frame"] == u["frame"] + 1 and v["tick"] >= u["tick"]
                for u, v in zip(rows, rows[1:])
            )
        )
        gameplay_errors = [
            s
            for s in rows
            if any(s[k] for k in ["combat_error1", "combat_error2", "effects_error"])
        ]
        cuts = list(re.finditer(r"^RESET .*$", text, re.M))
        target = text[cuts[-1].start() :] if cuts else text
        audio = [state(l) for l in target.splitlines() if l.startswith("AUDIO ")]
        audio_errors = [
            s
            for s in audio
            if any(s[k] for k in ["gaps", "missing", "cache_errors", "backpressure_waits"])
        ]
        heaps = [state(l)["free"] for l in target.splitlines() if l.startswith("HEAP ")]
        result = {
            "stage": stage,
            "label": catalog[stage],
            "passed": not error and complete and not gameplay_errors and not audio_errors,
            "error": error,
            "complete_window": complete,
            "edge_tolerance_ticks": edge,
            "actual_tick_bounds": [rows[0]["tick"], rows[-1]["tick"]] if rows else None,
            "capture_reused": bool(a.reuse_capture),
            "reset": reset,
            "presentations": len(rows),
            "performance": None if a.dense or a.observer or not complete else summarize(rows),
            "observed_performance": None if a.dense or not complete else summarize(rows),
            "minimum_sampled_heap_free": min(heaps) if heaps else None,
            "gameplay_errors": gameplay_errors,
            "audio_observations": len(audio),
            "audio_errors": audio_errors,
            "body_backend_reports": [
                l for l in target.splitlines() if l.startswith("FIGHTER_RDP_ACTIVE ")
            ],
            "log": {"path": str(q.log_path), **ident(q.log_path)},
        }
        assert ident(rom) == pin
        results.append(result)
        (o / f"stage-{stage}.json").write_text(json.dumps(result, indent=2) + "\n")
        print(
            json.dumps(
                {
                    "stage": stage,
                    "label": catalog[stage],
                    "passed": result["passed"],
                    "FPS": result["performance"]["render_fps"] if result["performance"] else None,
                }
            ),
            flush=True,
        )
    report = {
        "passed": all(v["passed"] for v in results),
        "ROM": pin,
        "ROM_path": str(rom),
        "scope": description or __doc__,
        "dense_diagnostic": a.dense,
        "observer_diagnostic": a.observer,
        "characters": [0, 1],
        "custom_CPU": False,
        "replay_mode": 2,
        "tick_window": [60, 1200],
        "runner": ident(Path(__file__)),
        "results": results,
        "edge_policy": "At most one observed presentation tick interval at window edges"
        if presentation_edges
        else "Original flat four-tick edge gate",
        "limits": "One fixed replay per stage. Includes idle/crouch/jump/contact/six attack buttons; not all moves/characters/stage falls/effect-heavy worst cases. Setup loads preceding arenas in the explicit catalog; timed window excludes setup and first60ticks. Sampled heap is not peak acceptance. Missing backend counter report does not prove GPU inactivity.",
    }
    (o / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n")
    assert report["passed"], "One or more arenas failed; inspect individual receipts."


if __name__ == "__main__":
    main()
