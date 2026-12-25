#!/usr/bin/env python3
"""Run/check a private normal-menu combo with matched audio epochs."""

import argparse
import json
import shutil
from pathlib import Path

import ares
from analyze_real_combo import analyze
from check_cumulative_stack_benchmark import ident, rows, same

ROOT = Path(__file__).resolve().parents[3]
ARES = None  # ares.Ares reads ARES_QA


def validate(prepared, log, reference=None):
    if json.loads((prepared / "build.json").read_text()).get("two_player"):
        from check_two_player_audio_combo import validate as validate_two_player

        return validate_two_player(prepared, log, reference)
    result = analyze(prepared, log)
    text = log.read_text()
    begin = None
    origin = None
    pending = active = False
    events = []
    for line in text.splitlines():
        if line.startswith("UI_PHASE "):
            phase = rows(line, "UI_PHASE")[0]
            if phase["phase"] == "2" and phase["game_tick"] == "0":
                origin = int(phase["tick"])
        if line.startswith("CB_AUDIO_BEGIN "):
            assert not active and begin is None, "Multiple game audio epochs"
            pending = active = True
        elif pending and line.startswith("AUDIO "):
            begin = rows(line, "AUDIO")[0]
            pending = False
        elif active and line.startswith("AUDIO_EVENT "):
            event = rows(line, "AUDIO_EVENT")[0]
            if event["source"] == "8800c38c":
                assert origin is not None and event["command"] == "1388"
                event["tick"] = str(int(event["tick"]) - origin)
                same(event["tick"], "32", "READY cue timing")
            events.append(event)
        elif line.startswith("CB_COMPLETE "):
            active = False
    assert begin is not None and begin["tick"] == "0"
    same([int(s["tick"]) for s in result["states"]], list(range(60, 601, 60)), "state coverage")
    end = result["fixed_tick_audio"]
    result.update(
        audio_begin=begin,
        game_audio_events=events,
        ready_session_origin=origin,
        game_sample_delta=int(end["samples"]) - int(begin["samples"]),
        automenu=rows(text, "CB_AUTOMENU"),
        automenu_ready=rows(text, "CB_AUTOMENU_READY"),
        sha256=result["ROM"]["sha256"],
    )
    policy = rows(text, "AUDIO_COMBO_POLICY")
    metadata = json.loads((prepared / "build.json").read_text())
    if metadata.get("startup_settings"):
        from combo_startup_policy import numeric

        expected = numeric(metadata["startup_settings"])
        actual = rows(text, "CB_STARTUP_SETTINGS")
        same(actual, [expected], "inherited effective startup settings")
        same(
            {r["text_on"] for r in result["frames"]},
            {expected["combo_text"]},
            "combo text continuity",
        )
        same(rows(text, "OPT_SETTINGS"), [], "menu telemetry remains inactive")
        result["effective_policy"] = actual[0]
        result["startup_settings"] = metadata["startup_settings"]
    if "modules" in metadata:
        same(len(policy), 1, "required effective policy")
    if policy:
        same(len(policy), 1, "effective audio policy coverage")
        same(
            policy[0],
            {
                "pages": "64",
                "catalogue": "78",
                "slots": "2",
                "shadows": "1",
                "blood": "0",
                "sound": "1",
            },
            "302 effective policies",
        )
        result["effective_policy"] = policy[0]
    if metadata.get("boot_mode") is not None:
        modes = rows(text, "AUDIO_EXACT_MODE")
        same(
            modes,
            [{"mode": str(metadata["boot_mode"]), "same_code_layout": "1"}],
            "boot policy word",
        )
        result["exact_mode"] = metadata["boot_mode"]
    if rows(text, "VADPCM_DIRECT"):
        epoch = text.split("CB_AUDIO_BEGIN ", 1)[1].split("CB_COMPLETE ", 1)[0]
        direct = rows(epoch, "VADPCM_DIRECT")
        windows = rows(epoch, "VADPCM")
        same(len(direct), len(windows), "direct report coverage")
        assert len(direct) >= 2 and direct[-1]["tick"] == "600"
        enabled = int(direct[0]["enabled"])
        if metadata.get("boot_mode") is not None:
            same(enabled, int(bool(metadata["boot_mode"] & 8)), "direct policy")
        for d, w in zip(direct, windows):
            same((d["frame"], d["tick"]), (w["frame"], w["tick"]), "direct/window alignment")
            same(int(d["enabled"]), enabled, "direct policy continuity")
            assert 0 <= int(d["direct_windows"]) <= int(w["windows"])
        admitted = int(direct[-1]["direct_windows"]) - int(direct[0]["direct_windows"])
        total = int(windows[-1]["windows"]) - int(windows[0]["windows"])
        fallback = int(windows[-1]["fallback_frames"]) - int(windows[0]["fallback_frames"])
        if enabled:
            assert 0 < admitted <= total
            assert (fallback + 7) // 8 <= total - admitted <= fallback, "native fallback coverage"
        else:
            same(admitted, 0, "disabled direct path")
        result["direct_output"] = dict(
            enabled=enabled,
            admitted_windows=admitted,
            total_windows=total,
            fallback_voice_frames=fallback,
        )
    if rows(text, "AP_SCHEMA"):
        from check_audio_profile import analyze as analyze_profile

        result["audio_profile"] = analyze_profile(text)
    assert len(result["automenu_ready"]) == 1 and result["automenu"], "Automenu not exercised"
    same(result["game_sample_delta"], 317861, "normal-menu Game0..600 samples")
    vadpcm = rows(text, "VADPCM")
    assert vadpcm
    assert all(int(v[k]) == 0 for v in vadpcm for k in ("mixed_rails", "output_clamps"))
    assert all(
        int(a[k]) == 0 for a in rows(text, "AUDIO") for k in ("missing", "gaps", "cache_errors")
    )
    if reference:
        ref = json.loads(reference.read_text())
        assert ref["passed"] and ref["Ares_only"]
        for field in (
            "states",
            "game_audio_events",
            "game_sample_delta",
            "automenu",
            "automenu_ready",
        ):
            same(result[field], ref[field], field)
        for epoch in ("audio_begin", "fixed_tick_audio"):
            for field in ("samples", "events", "pcm_fnv", "source_silent"):
                same(result[epoch][field], ref[epoch][field], epoch + " " + field)
        result["reference"] = {"path": str(reference), **ident(reference)}
    result["limits"] += (
        " Exact PCM hashes require matched actual UI/READY start and end epochs. No physical timing or DAC listening gate."
    )
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prepared", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--log", type=Path, help="Check an existing log without launching Ares")
    parser.add_argument("--ares", default=ARES)
    parser.add_argument("--exact-mode", type=int, choices=range(8))
    args = parser.parse_args()
    prepared, output = args.prepared.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    log = args.log.resolve() if args.log else None
    if log is None:
        settings_dir = output / "platform/n64/tools"
        settings_dir.mkdir(parents=True)
        shutil.copy2(ROOT / "platform/n64/tools/ares-stage-check.bml", settings_dir)
        ares.ROOT = output
        run = ares.Ares(
            str(prepared / "ki-perf.z64"),
            label="audio-combo",
            executable=args.ares,
            run_for_ms=420000,
        )
        (output / "run.json").write_text(
            json.dumps(
                {"args": run.args, "pid": run.process.pid, "ROM": ident(prepared / "ki-perf.z64")},
                indent=2,
            )
            + "\n"
        )
        try:
            if args.exact_mode is not None:
                run.wait("AUDIO_EXACT_WAIT ", timeout=120)
                for bit, button in ((1, "z"), (2, "l"), (4, "r")):
                    if args.exact_mode & bit:
                        run.command("input hold p1:" + button + " 600000")
                run.command("input hold p1:start 600000")
                mode = run.wait("AUDIO_EXACT_MODE ", timeout=30)
                same(int(mode["mode"]), args.exact_mode, "runtime audio mode")
                run.command("input release all")
            run.wait("CB_AUTOMENU_READY ", timeout=120)
            print("Normal READY reached", flush=True)
            run.wait("CB_COMPLETE ", timeout=120)
        finally:
            run.close()
        log = run.log_path
    result = validate(prepared, log, args.reference)
    if args.exact_mode is not None:
        modes = rows(log.read_text(), "AUDIO_EXACT_MODE")
        same(
            modes, [{"mode": str(args.exact_mode), "same_executable": "1"}], "runtime mode coverage"
        )
        result["exact_mode"] = args.exact_mode
    (output / "acceptance.json").write_text(json.dumps(result, indent=2) + "\n")
    print(
        json.dumps(
            {
                "passed": True,
                "ROM": result["ROM"],
                "audio_begin": result["audio_begin"]["pcm_fnv"],
                "audio_end": result["fixed_tick_audio"]["pcm_fnv"],
                "sample_delta": result["game_sample_delta"],
                "FPS": {w["window"]: w["rendered_FPS"] for w in result["summary"]},
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
