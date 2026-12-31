#!/usr/bin/env python3
"""Build and run the inactive original-AI core tests with full ASan+UBSan.

Compiles the pure-core and cpu_ai*.c sources once into a private static archive (plus one without
combat.o for tests that #include the actual combat.c), then builds each listed
test against it and runs it with its retained fixture arguments. Use after a
shared-owner or checkpoint-schema change instead of rebuilding tests by hand.

  python3 tools/verify/run_core_ai_tests.py --out <fresh-dir> [--only name ...] [--opt O1]

Use --reference-dir or ARCADE_REFERENCE_DIR for cases that need private captures.
Missing requested fixtures fail the run. Writes <out>/report.json with commands and output.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from arcade_inputs import require_directory
from core_paths import core_files, core_path
import argparse
import hashlib
import json
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
P3 = Path("cpu-ai-recon/2026-10-12-pass3")
BANK = REPO / "assets/generated/hit-effects.bin"
HISTORY = Path("native-macos/history/p1-freeze-held-inside.input")
QA_INPUTS = Path("native-macos/results-2026-10-08/qa")
PROJECTILE_CONSUMER = Path("native-macos/projectile-consumer")

# name -> fixture arguments (tests that #include core/combat/combat.c are detected).
TESTS = {
    "objects": [],
    "roots": [Path("native-milestone/ram.bin")],
    "selector": [P3 / "selector-controls-runtime-v1/selector-reference.txt"],
    "controls": [P3 / "selector-controls-runtime-v1/controls-reference.txt"],
    "policy": [
        P3 / "initial-timed-runtime-v1/policy-reference.txt",
        P3 / "selector-controls-runtime-v1/selector-reference.txt",
    ],
    "initial": [P3 / "initial-timed-runtime-v1/initial-reference.txt"],
    "lifecycle": [P3 / "lifecycle-runtime-v1/pre.bin", P3 / "lifecycle-runtime-v1/post.bin"],
    "native_arcade": [],
    "native_projectiles": [
        PROJECTILE_CONSUMER / "jago/pre-game.bin",
        PROJECTILE_CONSUMER / "jago/native-corpus.txt",
        PROJECTILE_CONSUMER / "fulgore/pre-game.bin",
        PROJECTILE_CONSUMER / "fulgore/native-corpus.txt",
    ],
    "hints": [P3 / "hint-runtime-v1/events.log"],
    "hint_hooks": [],
    "checked_hints": [],
    "adaptive_hint_loop": [P3 / "adaptive-hint-runtime-v5", P3 / "adaptive-hint-fixture-v3"],
    "raw_direct": [],
    "simulation_phase": [],
    "landing_bf": [BANK],
    "floor_phase": [P3 / "floor-9e-native-corpus-v1/corpus.txt", BANK],
    "guard_input": [P3 / "guard-input-native-v1/corpus.txt", BANK],
    "jump_gate_state": [BANK, HISTORY, P3 / "jump46-native-v1/v65-stream.bin"],
    "jump_gate": [P3 / "jump46-phase-v1/native-corpus.txt", BANK],
    "actor_prefix": [P3 / "actor-prefix-a5-v1/native-corpus.txt", BANK],
    "effect_lifetime": [BANK],
    "emitter_checked": [BANK, P3 / "emitter-checked-source-v2/corpus.txt"],
    "emitter_birth": [BANK, P3 / "emitter-birth-source-v2/corpus.txt"],
    "emitter_constructor": [BANK, P3 / "emitter-constructor-source-v6/native-corpus.txt"],
    "effect_spans": [BANK, P3 / "effect-span-candidate-v1/source-v2/native-corpus.txt"],
    "blood_phase": [P3 / "blood-checked-candidate-v1/source-v2/native-corpus.txt"],
    "blood_composed": [BANK, P3 / "blood-composed-candidate-v1/source-v7/native-corpus.txt"],
    "blood_owner_state": [BANK, P3 / "blood-canonical-candidate-v1/fixtures/v69-stream.bin"],
    "effect_config": [P3 / "effect-config-candidate-v1/source-v1/corpus.txt"],
    "presentation_owner_state": [
        BANK,
        P3 / "palette-config-owner-candidate-v1/fixtures/v70-stream.bin",
        P3 / "palette-config-owner-candidate-v1/source-final-v1/palette.txt",
        P3 / "palette-config-owner-candidate-v1/source-final-v1/config.txt",
    ],
    "effect_owner_state": [BANK, P3 / "emitter-owner-native-v1/v67-stream.bin"],
    "permission_625c": [P3 / "permission-625c-native-v1/corpus.txt"],
    "permission_41": [P3 / "permission-41-native-v1/corpus.txt"],
    "vm_cursor": [P3 / "vm-cursor-audit-v4/cases.txt"],
    "vm_jump_targets": [P3 / "vm-jump-target-candidate-v1/corpus.txt"],
    "vm_cancel_register": [P3 / "vm-cancel-register-v1/corpus.txt"],
    "vm_held_branch": [P3 / "vm-held-branch-candidate-v1/source-v1/source5-corpus.txt"],
    "vm_conditional_targets": [P3 / "vm-conditionals-candidate-v1/source-v1/corpus.txt"],
    "vm_finisher_targets": [P3 / "vm-finisher-target-candidate-v1/source-v1/corpus.txt"],
    "vm_byte_equality": [P3 / "vm-byte-equality-candidate-v1/source-v1/corpus.txt"],
    "vm_guard_register": [P3 / "vm-guard-register-candidate-v1/source-v1/corpus.txt"],
    "threat_geometry": [P3 / "threat-geometry-native-v2/corpus.txt"],
    "idle_selection": [P3 / "idle-selection-source-v4"],
    "idle_owners": [P3 / "idle-rates-source-v2", P3 / "idle-owner-v68-fixture-v1/v68-stream.bin"],
    "idle_entry": [P3 / "idle-entry-source-v3"],
    "effect_delete": [BANK, P3 / "effect-delete-repair-source-v1/terminal-corpus.txt"],
    "reaction_f4": [
        BANK,
        HISTORY,
        P3 / "f4-native-v1/v66-stream.bin",
        P3 / "f4-native-v1/prefix-corpus.txt",
    ],
    "cycles": [
        P3 / "engine-runtime-v1/pre-1.bin",
        P3 / "engine-runtime-v1/post-1.bin",
        P3 / "engine-runtime-v1/counts-1.txt",
    ],
    "cycles_case2": [
        P3 / "engine-runtime-v1/pre-2.bin",
        P3 / "engine-runtime-v1/post-2.bin",
        P3 / "engine-runtime-v1/counts-2.txt",
    ],
    "checked_rng": [
        P3 / "engine-runtime-v1/pre-1.bin",
        P3 / "engine-runtime-v1/post-1.bin",
        P3 / "engine-runtime-v1/counts-1.txt",
        P3 / "engine-runtime-v1/pre-2.bin",
        P3 / "engine-runtime-v1/counts-2.txt",
    ],
    "damage": [P3 / "damage-prefix-v3/corpus.txt"],
    "floor_state": [BANK, HISTORY, P3 / "floor-9e-native-v1/v64-stream.bin"],
    "working_input": [],
    "working_lifetime": [P3 / "working-input-lifetime-v1/corpus.txt"],
    "working_gates": [P3 / "separation-61f4-binding-v1/corpus-native.txt"],
    "raw_history": [],
    "raw_motion": [],
    "raw_motion_reference": [
        P3 / "raw-motion-boundary-runtime-v2/pre.bin",
        P3 / "raw-motion-boundary-runtime-v2/post.bin",
        "1",
    ],
    "raw_command": [],
    "actor_state": [
        BANK,
        HISTORY,
        P3 / "native-actor-owner/baseline-v56.bin",
        P3 / "native-actor-owner/candidate-v57.bin",
    ],
    "shared_state": [BANK, HISTORY, P3 / "free-flags-native/candidate-v58.bin"],
    "contact_byte": [
        P3 / "contact-byte-runtime-v1",
        BANK,
        HISTORY,
        P3 / "contact-byte-root/v60-stream.bin",
    ],
    "finishing_locks": [],
    "native": [P3 / "entry-begin-runtime-v4/pre.bin", P3 / "interrupt-runtime-v1/post-1.bin"],
    "actor_predicates": [P3 / "field-reader-v1/corpus.txt"],
    "native_pool": [P3 / "pool-binding-v1/corpus.txt"],
    "raw34_borrow": [P3 / "group34-borrow-v1/corpus.txt"],
    "palette_commands": [P3 / "palette-command-candidate-v1/source/corpus.txt"],
    "palette_cached": [P3 / "palette-cached-candidate-v1/source/corpus.txt"],
    "palette_body": [P3 / "palette-body-candidate-v1/source/corpus.txt"],
    "palette_asset_load": [P3 / "palette-asset-load-candidate-v1/source/corpus.txt"],
    "palette_scene": [P3 / "palette-scene-candidate-v1/source/corpus.txt"],
    "palette_pending_load": [P3 / "palette-pending-load-candidate-v1/source/corpus.txt"],
    "palette_scene_init": [P3 / "palette-scene-init-candidate-v1/source/corpus.txt"],
    "crouch_provider": [P3 / "crouch-pose-native-v1/source-final-v2/corpus.txt"],
    "crouch_pose": [P3 / "crouch-pose-native-v1/source-final-v2/corpus.txt"],
    "character_sound": [P3 / "character-sound-candidate-v1/source-v3/corpus.txt"],
    "shared_sound_vm": [
        Path("native-milestone/ram.bin"),
        P3 / "shared-sound-vm-native-v1/corpus.txt",
    ],
    "vm_group_width": [P3 / "vm-group-width-native-v1/corpus.txt"],
    "vm_group_add47": [P3 / "vm-group-add47-native-v1/corpus.txt"],
    "character_sound_data": [
        P3 / "character-sound-candidate-v1/source-v3/corpus.txt",
        P3 / "character-sound-data-candidate-v1/cells.txt",
    ],
    "tj_wait": [P3 / "sabre-tj-fixtures-source-v3/tj-wait-inputs.txt"],
    "native_engine": [
        P3 / "engine-runtime-v1/pre-1.bin",
        P3 / "engine-runtime-v1/post-1.bin",
        P3 / "engine-runtime-v1/counts-1.txt",
    ],
    "axis": [P3],
    "match_clock": [],
    "match_clock_update": [],
    "danger_expiry": [Path("native-milestone/ram.bin")],
    "raw_step": [
        BANK,
        QA_INPUTS / "life1.input",
        QA_INPUTS / "life2.input",
        QA_INPUTS / "continuous-hp-p2.input",
        HISTORY,
    ],
    "raw_admission": [BANK],
    "engine_bind": [
        P3 / "axis-runtime-v3/pre-1.bin",
        P3 / "contact-byte-runtime-v1/pre.bin",
        P3 / "direct-runtime-observer-control-v1/pre.bin",
        P3 / "direct-runtime-permission-v2/pre.bin",
        P3 / "engine-runtime-v1/pre-1.bin",
        P3 / "engine-runtime-v1/pre-2.bin",
        P3 / "entry-begin-runtime-v4/pre.bin",
        P3 / "interrupt-runtime-v1/pre-1.bin",
        P3 / "interrupt-runtime-v1/pre-2.bin",
        P3 / "lifecycle-runtime-v1/pre.bin",
        P3 / "match-clock-boundary-runtime-v1/pre.bin",
        P3 / "objects-runtime-v2/pre-1.bin",
        P3 / "objects-runtime-v2/pre-2.bin",
        P3 / "raw-motion-boundary-runtime-v2/pre.bin",
        P3 / "result-clock-runtime-v2/pre-0.bin",
        P3 / "result-clock-runtime-v2/pre-1.bin",
    ],
    "composed_tick": [BANK],
    "attract": [
        BANK,
        REPO / "assets/generated/hud.bin",
        REPO / "assets/generated/stage6/cache.bin",
        REPO / "assets/generated/stage7/cache.bin",
        REPO / "assets/generated/stage8/cache.bin",
    ],
    "experiment": [
        BANK,
        REPO / "assets/generated/stage6/cache.bin",
        REPO / "assets/generated/stage8/cache.bin",
        REPO / "assets/generated/hud.bin",
    ],
    "raw_actor_bridge": [BANK, P3 / "engine-runtime-v1/pre-1.bin"],
    "raw_feed": [BANK, P3 / "engine-runtime-v1/pre-1.bin", P3 / "engine-runtime-v1/counts-1.txt"],
    # Diagnostic: exits0 and prints the native/original selector divergence table.
    "selector_shadow": [
        BANK,
        QA_INPUTS / "life1.input",
        QA_INPUTS / "life2.input",
        QA_INPUTS / "continuous-hp-p2.input",
        HISTORY,
    ],
}

# Gameplay tests. Each is tests/core/<name>.c and links the same core.
TESTS |= {
    "random": [],
    "threat_snapshot": [],
    "direct": [],
    "result_clock": [],
    "cinder_embers": [],
    "cpu_rules": [],
    "exhausted_air_hit": [],
    "projected_contact": [],
    "projected_particles": [],
    "projected_resource_depth": [],
    "projectile_audio": [],
    "projectile_clash": [BANK],
    "riptor_juggle": [],
    "castle_rooftop_crossover_axis": [],
    "eyedol_boss_moves": [BANK],
    "eyedol_launch": [BANK],
    "eyedol_ultra": [
        BANK,
        REPO / "assets/generated/stage6/cache.bin",
        REPO / "assets/generated/stage7/cache.bin",
        REPO / "assets/generated/stage8/cache.bin",
        REPO / "assets/generated/stage9/cache.bin",
    ],
    "tj_ultra": [BANK],
    "thunder_juggle": [BANK],
    "fulgore_eye_laser": [BANK],
    "glacius_ambient": [BANK],
    "projected_hit_effects": [BANK],
    "special_strengths": [BANK],
    "castle_rooftop_turn_axis": [BANK],
}

# Platform-independent sources the AI tests link (fighters/hud need ki_platform.h).
PURE_CORE = [
    "game",
    "state",
    "simulation",
    "combat",
    "commands",
    "animation",
    "effects",
    "palette_commands",
    "effect_config",
    "character_sound",
    "character_sound_data",
    "character_sound_call",
]

FLAGS = [
    "-std=c11",
    "-g",
    # The warnings in warnings.mk, as errors.
    "-Wall",
    "-Wextra",
    "-Wshadow",
    "-Wundef",
    "-Wformat=2",
    "-Wpointer-arith",
    "-Wstrict-prototypes",
    "-Wwrite-strings",
    "-Werror",
    "-pedantic",
    "-ffp-contract=off",
    "-fsanitize=address,undefined",
    "-fno-sanitize-recover=all",
    "-fno-omit-frame-pointer",
    f"-I{REPO}",
    f"-I{REPO / 'core'}",
]


def run(command, log):
    # Concurrent workers must not replace an archive while another test links it.
    # Record the actual link input rather than hashing a mutable path at suite end.
    linking = Path(str(command[0])).name in ("clang", "cc", "gcc", "clang++", "c++", "g++", "ld")
    archives = {
        str(c): hashlib.sha256(Path(c).read_bytes()).hexdigest()
        for c in command
        if linking and str(c).endswith(".a") and Path(c).is_file()
    }
    started = time.perf_counter()
    result = subprocess.run([str(c) for c in command], capture_output=True, text=True, cwd=REPO)
    elapsed = time.perf_counter() - started
    stable = all(
        Path(p).is_file() and hashlib.sha256(Path(p).read_bytes()).hexdigest() == h
        for p, h in archives.items()
    )
    if not stable:
        result.returncode = 1
        result.stderr += "\nArchive changed during link; this result is invalid.\n"
    log.append(
        {
            "command": [str(c) for c in command],
            "returncode": result.returncode,
            "output": (result.stdout + result.stderr)[-4000:],
            "archive_sha256": archives,
            "archives_stable": stable,
            "command_seconds": elapsed,
        }
    )
    return result


def result_summary(results):
    passed = sum(status.startswith("PASS") for status in results.values())
    skipped = sum(status.startswith("SKIP") for status in results.values())
    failures = [name for name, status in results.items() if not status.startswith(("PASS", "SKIP"))]
    return {
        "total": len(results),
        "passed": passed,
        "failed": len(failures),
        "skipped": skipped,
        "failures": failures,
    }


def main():
    started = time.perf_counter()
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    parser.add_argument("--only", nargs="+", choices=TESTS)
    parser.add_argument("--reference-dir", type=Path)
    parser.add_argument("--opt", default="O1")
    args = parser.parse_args()
    selected = args.only or TESTS
    reference_dir = None
    if any(
        isinstance(path, Path) and not path.is_absolute()
        for name in selected
        for path in TESTS[name]
    ):
        reference_dir = require_directory(
            parser, args.reference_dir, "--reference-dir", "ARCADE_REFERENCE_DIR"
        )
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=False)
    flags = [f"-{args.opt}"] + FLAGS
    log, objects = [], []
    core = [core_path(REPO, f"{n}.c") for n in PURE_CORE] + sorted(core_files(REPO, "cpu_ai*.c"))
    for source in core:
        obj = out / (source.stem + ".o")
        if run(["clang", *flags, "-c", source, "-o", obj], log).returncode:
            print(f"BUILD core/{source.name} FAILED", file=sys.stderr)
            json.dump(log, open(out / "report.json", "w"), indent=1)
            return 1
        objects.append(obj)
    full, no_combat = out / "libcore.a", out / "libcore-nocombat.a"
    run(["ar", "rcs", full, *objects], log)
    run(["ar", "rcs", no_combat, *[o for o in objects if o.name != "combat.o"]], log)
    results, failed = {}, 0
    for name in selected:
        source = REPO / f"tests/core/cpu_ai_{name}.c"
        if not source.is_file():
            source = REPO / f"tests/core/{name}.c"
        fixture = [
            reference_dir / path if isinstance(path, Path) and not path.is_absolute() else path
            for path in TESTS[name]
        ]
        missing = [str(a) for a in fixture if isinstance(a, Path) and not a.exists()]
        if missing:
            results[name] = f"FAIL missing {missing}"
            failed += 1
            continue
        # checked_hints reuses hint_hooks.c, which includes the private combat
        # implementation. It must follow the same no-combat linkage contract.
        archive = (
            no_combat
            if name == "checked_hints" or 'core/combat/combat.c"' in source.read_text()
            else full
        )
        binary = out / name
        test_flags = flags + (
            [f"-I{REPO / 'build/generated'}"]
            if name in ("character_sound_data", "raw_actor_bridge")
            else []
        )
        extra_sources = (
            [REPO / "runtime/arcade_ai.c", REPO / "runtime/projected_stage.c"]
            if name in ("experiment", "attract")
            else []
        )
        built = run(
            ["clang", *test_flags, source, *extra_sources, archive, "-lm", "-o", binary], log
        )
        if built.returncode:
            results[name] = "BUILD FAILED"
            failed += 1
            continue
        if name == "raw_actor_bridge":
            fixture += [out / "raw-actor-bridge.state", "1"]
        ran = run([binary, *fixture], log)
        tail = (ran.stdout.strip().splitlines() or [""])[-1]
        results[name] = ("PASS " if not ran.returncode else "FAIL ") + tail[:200]
        failed += bool(ran.returncode)
    for name, status in results.items():
        print(f"{name}: {status}")
    summary = result_summary(results)
    print(
        "SUMMARY total={total} pass={passed} fail={failed} skip={skipped} failures=".format(
            **summary
        )
        + (",".join(summary["failures"]) or "none")
    )
    json.dump(
        {
            "opt": args.opt,
            "results": results,
            "summary": summary,
            "log": log,
            "suite_wall_seconds": time.perf_counter() - started,
            "command_seconds": sum(row["command_seconds"] for row in log),
        },
        open(out / "report.json", "w"),
        indent=1,
    )
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
