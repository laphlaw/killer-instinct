#!/usr/bin/env python3
"""Build and analyze a seeded, private N64 fight-performance sweep."""

import argparse
from bisect import bisect_left
from collections import Counter
from fractions import Fraction
import hashlib
from itertools import groupby
import json
import os
from pathlib import Path
import random
import re
import shutil
from statistics import median, quantiles
import subprocess
import time

from ares import DEFAULT_ARES, Ares
import fight_performance_limits as limits
from n64_sdk import N64_GCCPREFIX

ROOT = Path(__file__).resolve().parents[3]
ROM_NAME = "Killer-Instinct.z64"
ELF_NAME = "Killer-Instinct.elf"
CPU_SAMPLE_PERIOD_US = 5500
CPU_SAMPLE_CAPACITY = 256
# The place in each menu label, by arcade ID.
STAGES = {
    int(stage): label
    for stage, label in sorted(
        re.findall(r', (\d+), "[^":]+: ([^"]+)"\)', (ROOT / "core/stages.h").read_text()),
        key=lambda row: int(row[0]),
    )
}
EXPLORE_SCENE_FIRST = 10
SCENE_EVENTS = {
    "fall",
    "drop",
    "ultra",
    "finisher",
    "lightning",
    "blood",
    "danger",
    "projectile_clash",
}
SCRIPT_COVERAGE = {
    "hit_ticks",
    "projectile_hit_ticks",
    "jump_frames",
    "camera_motion_frames",
    "jump_camera_motion_frames",
    "post_projectile_hit_frames",
    "post_projectile_hit_jump_camera_frames",
}
FIGHTERS = [
    "Combo",
    "Fulgore",
    "Sabrewulf",
    "Jago",
    "Orchid",
    "Thunder",
    "Glacius",
    "Cinder",
    "Riptor",
    "Spinal",
    "Eyedol",
]
HOOKS = ROOT / "platform/n64/tests/runtime/fight-explorer"
PROFILED = re.findall(
    r"^EXPLORE_WRAP_(?:VOID|BOOL)\((\w+),", (HOOKS / "session_driver.h").read_text(), re.M
)
SCOPE = (
    "Seeded in-engine bouts from the production N64 renderer. Submit intervals "
    "measure framebuffer submission cadence, with VI counts as context."
)
LAYOUT_PAD = """.section .text.explore_layout_pad,"ax",@progbits
.balign 32
.globl explore_layout_pad
explore_layout_pad:
.space %u
"""
FRAME_BUDGET_US = 1_000_000 / 58.981182643489
POST_PROJECTILE_HIT_WINDOW_TICKS = 48
FULL_BOUT_SCOPE = (
    "Unattended full Versus bouts on the current N64 renderer. Both seats use "
    "recovered AI with match audio. Eyedol and the unsupported AI on Sky are excluded."
)


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def cpu_sample_ranges(ranges, cases, ticks=None):
    selected = sorted(ranges)
    counts = Counter(case for case, _, _ in selected)
    if any(count > 4 for count in counts.values()):
        raise ValueError("CPU sampling accepts up to four ranges per case")
    ends = {}
    for case, first, last in selected:
        if not (0 <= case < cases and 1 <= first <= last < 65535 and last - first < 60):
            raise ValueError("CPU sampling requires an existing case and a range of 1–60 ticks")
        if (ticks is not None and last >= ticks) or first <= ends.get(case, 0):
            raise ValueError("CPU sampling ranges must be disjoint and end before the fight ends")
        ends[case] = last
    return selected, max(counts.values(), default=0)


def read_cpu_samples(path, config):
    marker = f"EXPLORE_CPU_ID id={config['id']} period_us={config['period_us']}"
    identified = False
    windows = []
    for line in path.read_text(errors="replace").splitlines():
        if not line.startswith("EXPLORE_CPU_"):
            continue
        if line == marker and not identified:
            identified = True
            continue
        if not identified or line.startswith("EXPLORE_CPU_ID"):
            raise ValueError("CPU sample log does not match the diagnostic build")
        if match := re.fullmatch(
            r"EXPLORE_CPU_WINDOW case=(\d+) first=(\d+) last=(\d+) count=(\d+) "
            r"lost=(\d+) gaps=(\d+) complete=([01])",
            line,
        ):
            case, first, last, count, lost, gaps, complete = map(int, match.groups())
            if lost or gaps or not complete or not 0 < count <= CPU_SAMPLE_CAPACITY:
                raise ValueError(f"Incomplete CPU sampling in case {case}, ticks {first}–{last}")
            windows.append(dict(case=case, first=first, last=last, count=count, pcs=[]))
        elif windows and (
            match := re.fullmatch(r"EXPLORE_CPU_PCS offset=(\d+) pcs=([0-9a-f,]+)", line)
        ):
            row = match[2].split(",")
            pcs = windows[-1]["pcs"]
            if (
                int(match[1]) != len(pcs)
                or len(pcs) + len(row) > windows[-1]["count"]
                or not 0 < len(row) <= 16
                or any(not re.fullmatch(r"[0-9a-f]{8}", pc) for pc in row)
            ):
                raise ValueError("Invalid or missing CPU sample records")
            pcs.extend(int(pc, 16) for pc in row)
        else:
            raise ValueError(f"Malformed CPU sample log entry: {line}")
    if (
        not identified
        or [[w["case"], w["first"], w["last"]] for w in windows]
        != [list(row) for row in config["ranges"]]
        or any(w["count"] != len(w["pcs"]) for w in windows)
    ):
        raise ValueError("Missing CPU sample windows or records")
    return windows


def cpu_symbols(elf, pcs):
    lines = subprocess.run(
        [N64_GCCPREFIX / "bin/mips64-elf-addr2line", "-a", "-f", "-C", "-e", elf],
        input="".join(f"0x{pc:08x}\n" for pc in sorted(pcs)),
        text=True,
        capture_output=True,
        check=True,
    ).stdout.splitlines()
    symbols = {
        int(address, 16): (name, location.removeprefix(f"{ROOT}/"))
        for address, name, location in zip(lines[::3], lines[1::3], lines[2::3], strict=True)
    }
    if symbols.keys() != pcs or len(lines) != 3 * len(pcs):
        raise ValueError("CPU sample symbolizer did not return one entry per address")
    return symbols


def cpu_profile_elf(folder, plan):
    elf = folder / ELF_NAME
    if config := plan.get("cpu_sampling"):
        if not elf.is_file() or sha(elf) != config["elf_sha256"]:
            raise ValueError("CPU sampling requires the exact ELF recorded in plan.json")
    return elf


def analyze_run(plan, path, folder):
    result = analyze(plan, path)
    if config := plan.get("cpu_sampling"):
        elf = cpu_profile_elf(folder, plan)
        windows = read_cpu_samples(path, config)
        symbols = cpu_symbols(elf, {pc for window in windows for pc in window["pcs"]})
        for window in windows:
            entries = [symbols[pc] for pc in window.pop("pcs")]
            window["routines"] = [
                dict(name=name, count=count)
                for name, count in Counter(name for name, _ in entries).most_common()
            ]
            window["locations"] = [
                dict(name=name, source=source, count=count)
                for (name, source), count in Counter(entries).most_common()
            ]
        result["cpu_sampling"] = dict(config, windows=windows)
    return result


def plan(seed, samples, selected, calibration, duel):
    rng = random.Random(seed)
    pool = sorted(selected or STAGES)
    order = []
    seats = list(range(10))
    rng.shuffle(seats)
    cpu = list(range(10 if duel else 11))
    rng.shuffle(cpu)
    for _ in range(samples):
        rng.shuffle(pool)
        order.extend(pool)
    scenarios = []
    for i, stage in enumerate(order):
        p1 = seats[i % len(seats)]
        p2 = cpu[i % len(cpu)]
        if stage == 9 and p2 == 10:
            p2 = rng.randrange(10)
        if p1 == p2:
            p2 = (p2 + 1) % (10 if duel or stage == 9 else 11)
        seed_base = rng.randrange((2**32 - 2) // 3) * 3
        scenarios.append([stage, p1, p2, seed_base + i // len(pool) % 3])
    controls = []
    for case in scenarios[:calibration]:
        controls.extend([*case, mode] for mode in (0, 1, 1, 0))
    return controls + [[*c, 1] for c in scenarios[calibration:]]


def load_scenes(path):
    """Read scene placements, pad runs and the events each scene must reach."""
    source = json.loads(path.read_text())
    defaults = source.pop("defaults", {})
    source["scenes"] = [defaults | scene for scene in source["scenes"]]
    cases, rows, pads = [], [], []
    for scene in source["scenes"]:
        runs = scene.get("pads", [])
        hits = scene.get("expected_hits", 0)
        clashes = scene.get("expected_projectile_clashes", 0)
        combo = scene.get("expected_grounded_combo_hits", 0)
        if (
            scene["stage"] not in STAGES
            or not all(0 <= scene[k] < len(FIGHTERS) for k in ("p1", "p2"))
            or not EXPLORE_SCENE_FIRST < scene["ticks"] <= 600
            or type(hits) is not int
            or hits < 0
            or type(clashes) is not int
            or clashes < 0
            or type(combo) is not int
            or combo < 0
            or (
                "expected_grounded_combo_hits" in scene
                and any(scene.get(key) for key in ("cpu_mask", "life_q8", "danger", "depleted"))
            )
            or set(scene["expect"]) - SCENE_EVENTS
            or any(
                len(run) != 3 or not all(type(v) is int and 0 <= v <= 1023 for v in run)
                for run in runs
            )
        ):
            raise ValueError(f"Invalid scene {scene['name']}")
        cases.append([scene["stage"], scene["p1"], scene["p2"], scene.get("seed", 0), 1])
        rows.append(
            [
                scene["ticks"],
                scene.get("cpu_mask", 0),
                scene.get("distance_q8", 0),
                scene.get("edge_q8", 0),
                scene.get("life_q8", 0),
                int(scene.get("danger", False)),
                int(scene.get("depleted", False)),
                int(scene.get("seeded", False)),
                len(pads),
                len(runs),
            ]
        )
        pads.extend(runs)
    if len({scene["name"] for scene in source["scenes"]}) != len(cases):
        raise ValueError("Scene names must be distinct")
    return source, cases, rows, pads


def scene_tables(source, rows, pads):
    def table(kind, name, values, pattern):
        return (
            f"static const {kind} {name}={{\n"
            + "".join(
                f"    {{{','.join(map(str, v))}}},\n" if pattern else f"    {v},\n" for v in values
            )
            + "};\n"
        )

    melee = any("expected_grounded_combo_hits" in scene for scene in source["scenes"])
    return (
        f"enum {{ EXPLORE_MELEE_SCENE = {int(melee)} }};\n"
        "typedef struct {\n"
        "    unsigned ticks, cpu_mask, distance_q8, edge_q8, life_q8, danger, depleted, seeded, pad_first, pad_count;\n"
        "} ExploreScene;\n"
        + table("ExploreScene", "explore_scenes[]", rows, True)
        # A CPU-only suite has no pad runs. Each scene still has pad_count=0,
        # but the compiled reader needs a valid array element type and bound.
        + table("uint16_t", "explore_pads[][3]", pads or [(0, 0, 0)], True)
        + table("uint8_t", "explore_load_stages[]", source["load_stages"], False)
    )


def load_input_script(path):
    script = json.loads(path.read_text())
    if ("inputs" in script) == ("pads" in script):
        raise ValueError("Script requires exactly one of inputs or pads")
    if "pads" in script:
        runs = script["pads"]
        if (
            not isinstance(runs, list)
            or any(
                not isinstance(run, list)
                or len(run) != 3
                or type(run[0]) is not int
                or not 1 <= run[0] <= 600
                for run in runs
            )
            or not 90 <= sum(run[0] for run in runs) <= 600
        ):
            raise ValueError("Script pads require runs of [ticks, p1, p2] totaling 90–600 ticks")
        inputs = [run[1:] for run in runs for _ in range(run[0])]
    else:
        inputs = script["inputs"]
    if (
        script["stage"] not in STAGES
        or not all(0 <= script[p] < 10 for p in ("p1", "p2"))
        or not isinstance(inputs, list)
        or not 90 <= len(inputs) <= 600
        or any(
            not isinstance(row, list)
            or len(row) != 2
            or not all(type(word) is int and 0 <= word <= 1023 for word in row)
            for row in inputs
        )
    ):
        raise ValueError(
            "Script requires a valid stage, two fighters, and 90–600 pairs of pad words"
        )
    return script, inputs


def build(args):
    out, parent = args.output.resolve(), args.parent.resolve()
    full_bouts = args.full_bouts
    sample_ranges = getattr(args, "sample_cpu", None)
    if sample_ranges and (args.scanout or args.frames or args.profile or args.layout_pad):
        raise ValueError(
            "CPU sampling uses a separate pass from scanout, frames, scopes and layouts"
        )
    if any(not 0 < pad <= 16384 or pad % 32 for pad in args.layout_pad or ()):
        raise ValueError("Use layout padding of 32 to 16384 bytes in steps of 32")
    if args.scenes and (full_bouts or args.duel or args.case_index or args.rebase_replay):
        raise ValueError("Scenes choose their own fighters, seats and length")
    if args.scanout and args.frames:
        raise ValueError("Scanout requires normal-speed timing")
    if args.frames and full_bouts:
        raise ValueError("Frames come from bounded fights")
    if full_bouts and (args.profile or args.input_script):
        raise ValueError("Full bouts use the two-CPU scheduler with between-bout telemetry")
    args.duel |= full_bouts
    if full_bouts and args.stage and 9 in args.stage:
        raise ValueError("Full bouts require two recovered CPUs, which do not support Sky")
    if not 90 <= args.ticks <= 600 or args.samples < 1 or args.calibrate < 0:
        raise ValueError(
            "Use 90–600 ticks, at least one sample, and a nonnegative calibration count"
        )
    parent_sha = sha(parent / ROM_NAME)
    replay_source = None
    input_source = None
    scripted_inputs = []
    scenes = None
    if args.scenes:
        source, cases, rows, pads = load_scenes(args.scenes)
        scenes = dict(sha256=sha(args.scenes), **source)
        args.ticks = max(row[0] for row in rows)
    elif args.input_script:
        if args.duel or args.case_index or args.rebase_replay:
            raise ValueError("An input script drives both seats")
        script, scripted_inputs = load_input_script(args.input_script)
        stage, p1, p2 = (script[k] for k in ("stage", "p1", "p2"))
        args.ticks = len(scripted_inputs)
        cases = [
            [stage, p1, p2, args.seed, mode] for mode in ((0, 1, 1, 0) if args.calibrate else (1,))
        ]
        input_source = dict(path=str(args.input_script.resolve()), sha256=sha(args.input_script))
        expected_events = script.get("expected_events", {})
        if not isinstance(expected_events, dict) or any(
            type(value) is not int or value < 0 for value in expected_events.values()
        ):
            raise ValueError("Script expected_events must map event names to nonnegative integers")
        if expected_events:
            input_source["expected_events"] = expected_events
        if "expected_coverage" in script:
            coverage = script["expected_coverage"]
            if (
                not isinstance(coverage, dict)
                or not coverage
                or set(coverage) - SCRIPT_COVERAGE
                or any(type(count) is not int or count < 1 for count in coverage.values())
            ):
                raise ValueError("Script expected_coverage requires named coverage minimums")
            if args.frames:
                raise ValueError("Script coverage requires timed frame submissions")
            input_source["expected_coverage"] = coverage
    elif args.replay_plan:
        saved = json.loads(args.replay_plan.read_text())
        if full_bouts != saved.get("full_bouts", False):
            raise ValueError("Use --full-bouts when replaying a saved full-bout plan")
        if full_bouts and not saved["duel"]:
            raise ValueError("A full-bout replay requires a saved two-CPU plan")
        indices = args.case_index or []
        if not indices or not all(0 <= i < len(saved["cases"]) for i in indices):
            raise ValueError("Choose existing --case-index values from the saved plan")
        selected = [saved["cases"][i][:4] for i in indices]
        if len({tuple(case) for case in selected}) != len(selected):
            raise ValueError("Each replay scenario must be distinct")
        if saved["playable_sha256"] != parent_sha and not args.rebase_replay:
            raise ValueError(
                "The production ROM differs from the saved plan. Use --rebase-replay to record a new baseline."
            )
        args.duel = saved.get("duel", False)
        args.seed = saved["seed"]
        if not full_bouts:
            args.ticks = saved["ticks"]
        modes = (0, 1, 1, 0) if args.calibrate and not full_bouts else (1,)
        cases = [[*case, mode] for case in selected for mode in modes]
        replay_source = dict(
            plan=str(args.replay_plan.resolve()),
            plan_sha256=sha(args.replay_plan),
            case_indices=indices,
            playable_sha256=saved["playable_sha256"],
        )
    else:
        if args.case_index or args.rebase_replay:
            raise ValueError("--case-index and --rebase-replay require --replay-plan")
        if full_bouts:
            stages = args.stage or [stage for stage in STAGES if stage != 9]
            seeded = plan(args.seed, (args.samples + 1) // 2, stages, 0, True)
            cases = []
            for sweep in range(args.samples):
                start = sweep // 2 * len(stages)
                cohort = seeded[start : start + len(stages)]
                cases.extend(
                    cohort
                    if sweep % 2 == 0
                    else [[stage, p2, p1, seed, detail] for stage, p1, p2, seed, detail in cohort]
                )
        else:
            cases = plan(args.seed, args.samples, args.stage, args.calibrate, args.duel)
    cpu_sampling = None
    if sample_ranges:
        ranges, slots = cpu_sample_ranges(
            sample_ranges, len(cases), None if full_bouts else args.ticks
        )
        cpu_sampling = dict(ranges=ranges, id=os.urandom(16).hex(), period_us=CPU_SAMPLE_PERIOD_US)
    out.mkdir(parents=True)
    header = (
        f"#define EXPLORE_PROFILE {int(args.profile)}\n"
        f"#define EXPLORE_SCRIPTED {int(bool(scripted_inputs))}\n"
        f"#define EXPLORE_SCRIPT_COVERAGE {int(bool((input_source or {}).get('expected_coverage')))}\n"
        f"#define EXPLORE_SCANOUT {int(args.scanout)}\n"
        f"#define EXPLORE_FULL_BOUTS {int(full_bouts)}\n"
        f"#define EXPLORE_SCENES {int(bool(scenes))}\n"
        f"#define EXPLORE_FRAMES {int(args.frames)}\n"
        f"enum {{ EXPLORE_FIRST={EXPLORE_SCENE_FIRST if scenes else 60}, EXPLORE_TICKS={args.ticks}, EXPLORE_DUEL={int(args.duel)} }};\n"
        "static const ExploreCase explore_cases[]={\n"
        + "".join("    {%u,%u,%u,UINT32_C(%u),%u},\n" % tuple(c) for c in cases)
        + "};\n"
    )
    if scripted_inputs:
        header += (
            "static const uint16_t explore_script[EXPLORE_TICKS][2]={\n"
            + "".join("    {%u,%u},\n" % tuple(row) for row in scripted_inputs)
            + "};\n"
        )
    if scenes:
        header += scene_tables(source, rows, pads)
    if args.frames:
        # An impossible case keeps the table from being empty.
        header += (
            "static const uint16_t explore_dumps[][2]={{UINT16_MAX,0},"
            + "".join("{%u,%u}," % tuple(d) for d in args.dump_frame or ())
            + "};\n"
        )
    if cpu_sampling:
        header += (
            f'#define EXPLORE_CPU_SAMPLE_ID "{cpu_sampling["id"]}"\n'
            f"#define EXPLORE_CPU_SLOTS {slots}\n"
            f"#define EXPLORE_CPU_PERIOD_US {CPU_SAMPLE_PERIOD_US}\n"
            f"#define EXPLORE_CPU_CAPACITY {CPU_SAMPLE_CAPACITY}\n"
            "static const unsigned explore_cpu_ranges[][3]={\n"
            + "".join("    {%u,%u,%u},\n" % tuple(row) for row in ranges)
            + "};\n"
        )
    (out / "fight-explorer-cases.h").write_text(header)
    if not (parent / "build-config.txt").is_file():
        raise ValueError(f"Missing playable build in {parent}")
    # The opening makefile adds some inputs by local name even when the game
    # objects are borrowed. Keep those inputs and the packed media with the
    # selected game so code and on-cartridge formats match in every layout.
    fixed_files = (
        "cart64-fmv.dfs",
        "cartridge_cinematics.h",
        "arcade_opening.o",
        "chicago_rooftop_painter.o",
    )
    opening = Path("opening-root/opening")
    library = Path("opening-t3d/build/libt3d.a")
    modules = [path.relative_to(parent) for path in sorted((parent / opening).glob("*.dso"))]
    for folder in (opening, library.parent):
        (out / folder).mkdir(parents=True)
    for name in (*fixed_files, *modules, library):
        shutil.copy2(parent / name, out / name)
    fixed_inputs = (*fixed_files, *modules, out / library)
    probes = ["main.o"]
    make = [f"SESSION_HOOKS := {HOOKS}", f"PLAYABLE_PARENT := {parent}"]
    rules = [f"main.o: LOCAL_FLAGS += -iquote {out} -DKI_N64_CART_USB_TRACE=1"]
    # The explorer enters fights directly. Let the linker discard the unused
    # menu renderer so the padded layouts have room for the combo HUD at boot.
    rules.append("N64_LDFLAGS += --wrap=ki_n64_frontend_draw")
    if args.profile:
        probes.append("hit_effects.o")
        rules.append(f"hit_effects.o: LOCAL_FLAGS += -include {HOOKS}/particle_probe.h")
        rules.append("N64_LDFLAGS += " + " ".join(f"--wrap={name}" for name in PROFILED))
    if args.duel:
        probes.append("arcade_ai.o")
        rules.append("arcade_ai.o: OBJECT_DEFINES += KI_ARCADE_AI_MUTES_ATTRACT=0")
    if args.layout_pad:
        # Moving every later function and table shows how much timing depends on cache placement.
        make.append("LAYOUT_OBJECT := layout_pad.o")
        rules += [
            "N64_LDFLAGS += --undefined=explore_layout_pad",
            "$(ROM).elf: $(LAYOUT_OBJECT)",
            "layout_pad.o: layout_pad.S",
            "\t$(N64_CC) -march=vr4300 -mabi=o64 -c $< -o $@",
        ]
    make += [
        f"PROBES := {' '.join(probes)}",
        "PLAYABLE_LINK_OBJECTS = $(LAYOUT_OBJECT) $(foreach obj,$(OBJECTS),$(if $(filter $(obj),$(PROBES)),$(obj),$(PLAYABLE_PARENT)/$(obj)))",
        f"include {ROOT}/platform/n64/mk/playable.mk",
        *rules,
    ]
    (out / "Makefile").write_text("\n".join(make) + "\n")
    saved = {
        "scope": FULL_BOUT_SCOPE if full_bouts else SCOPE,
        "seed": args.seed,
        "ticks": None if full_bouts else args.ticks,
        "cases": cases,
        "full_bouts": full_bouts,
        "duel": args.duel,
        "profile": args.profile,
        "frames": args.frames,
        "scanout": args.scanout,
        "replay_source": replay_source,
        "input_source": input_source,
        "scenes": scenes,
        "styles": ["close mix", "range and projectiles", "airborne and approach"],
        "playable_sha256": parent_sha,
    }
    if full_bouts and args.scanout:
        saved["full_scanout_ticks"] = True
        saved["full_scanout_submissions"] = True
    for index, pad in enumerate(args.layout_pad or (None,)):
        if pad is not None:
            (out / "layout_pad.S").write_text(LAYOUT_PAD % pad)
        # Only the layout object changes after the first successful link.
        borrowed = (*fixed_inputs, *probes) if index else fixed_inputs
        with (out / "build.log").open("a") as log:
            subprocess.run(
                ["gmake", "-j3", *(f"--assume-old={name}" for name in borrowed)],
                cwd=out,
                stdout=log,
                stderr=subprocess.STDOUT,
                check=True,
            )
        folder = out
        if pad is not None:
            folder = out / f"layout-{pad}"
            folder.mkdir()
            shutil.copyfile(out / ROM_NAME, folder / ROM_NAME)
        if cpu_sampling:
            saved["cpu_sampling"] = dict(cpu_sampling, elf_sha256=sha(folder / ELF_NAME))
        (folder / "plan.json").write_text(
            json.dumps(dict(saved, layout_pad=pad, sha256=sha(folder / ROM_NAME)), indent=2) + "\n"
        )
        print(folder / ROM_NAME)


def summarize_full_scanout(
    header, windows, worst=None, *, require_worst=False, require_submits=False
):
    """Nonoverlapping windows count transitions from one observed video field to the next."""
    if not header or header["missing"] or not windows or header["longest_hold"] < 1:
        raise ValueError("Incomplete full-bout scanout")
    previous = header["first_tick"]
    measured = []
    for i, window in enumerate(windows):
        fields = window["fields"]
        changes = window["changes"]
        if (
            not 0 < fields <= 60
            or (fields != 60 and i != len(windows) - 1)
            or not 0 <= changes <= fields
            or window["end_tick"] - previous < changes
            or (changes == 0 and window["end_tick"] != previous)
            or window["elapsed_us"] <= 0
        ):
            raise ValueError("Invalid full-bout scanout window")
        counters = {"submits", "repeat_submits", "repeat_swaps"}
        if require_submits or counters.intersection(window):
            # A queued picture can cross a window boundary on the three-buffer ring.
            if (
                not counters.issubset(window)
                or not 0 <= window["repeat_submits"] <= window["submits"] <= fields + 3
                or not 0 <= window["repeat_swaps"] <= fields - changes
                or abs(window["submits"] - changes - window["repeat_swaps"]) > 3
            ):
                raise ValueError("Invalid full-bout presentation counters")
        measured.append(
            dict(window, first_tick=previous, fps=changes * 1_000_000 / window["elapsed_us"])
        )
        previous = window["end_tick"]
    if sum(w["fields"] for w in measured) != header["fields"] - 1:
        raise ValueError("Missing full-bout scanout windows")
    full = [w for w in measured if w["fields"] == 60]
    worst_index, slowest = min(
        enumerate(full),
        key=lambda item: Fraction(item[1]["changes"], item[1]["elapsed_us"]),
        default=(None, None),
    )
    if worst is not None:
        index, ticks = worst
        consecutive = list(zip(ticks, ticks[1:]))
        if (
            slowest is None
            or index != worst_index
            or len(ticks) != 61
            or ticks[0] != slowest["first_tick"]
            or ticks[-1] != slowest["end_tick"]
            or not 0 <= ticks[0] <= ticks[-1] <= 65535
            or any(b < a for a, b in consecutive)
            or sum(a != b for a, b in consecutive) != slowest["changes"]
            or max(sum(1 for _ in run) for _, run in groupby(ticks)) > header["longest_hold"]
        ):
            raise ValueError("Invalid worst full-bout scanout ticks")
        slowest = dict(slowest, ticks=ticks)
    elif require_worst and slowest is not None:
        raise ValueError("Missing worst full-bout scanout ticks")
    changes = sum(w["changes"] for w in windows)
    elapsed = sum(w["elapsed_us"] for w in windows)
    return dict(
        fields=header["fields"],
        longest_hold_fields=header["longest_hold"],
        elapsed_us=elapsed,
        displayed_tick_changes=changes,
        displayed_tick_changes_per_second=changes * 1_000_000 / elapsed,
        complete_windows=len(full),
        windows_below_50=sum(w["fps"] < 50 for w in full),
        slowest_complete_window=slowest,
        windows=measured,
    )


def analyze_full_bouts(plan, path):
    bouts = []
    audio = display = worst = None
    windows = []
    completed = None
    for line in path.read_text(errors="replace").splitlines():
        if any(
            token in line
            for token in ("ASSERTION FAILED", "CPU EXCEPTION", "RDPQ VALIDATION ERROR")
        ):
            raise ValueError(f"Fatal N64 log entry: {line}")
        tag, _, payload = line.partition(" ")
        if tag not in (
            "AUDIO",
            "FULL_DISPLAY",
            "FULL_DISPLAY_WINDOW",
            "FULL_DISPLAY_WORST",
            "FULL_BOUT",
            "EXPLORE_DONE",
        ):
            continue
        fields = dict(re.findall(r"(\w+)=([^\s]+)", payload))
        if tag == "AUDIO":
            audio = fields
        elif tag == "FULL_DISPLAY":
            if display is not None:
                raise ValueError("Duplicate full-bout scanout header")
            display = {k: int(v) for k, v in fields.items()}
            if display["case"] != len(bouts) or windows:
                raise ValueError("Misordered full-bout scanout")
        elif tag == "FULL_DISPLAY_WINDOW":
            if display is None or worst is not None:
                raise ValueError("Misordered full-bout scanout window")
            windows.append({k: int(v) for k, v in fields.items()})
        elif tag == "FULL_DISPLAY_WORST":
            if display is None or not windows or worst is not None:
                raise ValueError("Misordered worst full-bout scanout ticks")
            worst = int(fields["window"]), [int(tick) for tick in fields["ticks"].split(",")]
        elif tag == "EXPLORE_DONE":
            completed = int(fields["cases"])
        else:
            bout = {
                key: int(value) if key not in ("file", "state", "sound") else value
                for key, value in fields.items()
            }
            assert bout["case"] == len(bouts)
            expected = plan["cases"][bout["case"]][:4]
            assert [bout[key] for key in ("stage", "p1", "p2", "seed")] == expected
            assert bout["mask"] == 3 and bout["phase"] == 4 and bout["failed"] == 0, bout
            assert bout["defeated"] or bout["clock"] >= 99 * 59, bout
            assert bout["intervals"] and bout["elapsed_us"] and bout["events"], bout
            assert audio and int(audio["tick"]) == bout["tick"], bout
            bout["audio"] = audio
            bout["fps"] = bout["intervals"] * 1_000_000 / bout["elapsed_us"]
            if plan.get("scanout"):
                bout["scanout"] = summarize_full_scanout(
                    display,
                    windows,
                    worst,
                    require_worst=plan.get("full_scanout_ticks", False),
                    require_submits=plan.get("full_scanout_submissions", False),
                )
            bouts.append(bout)
            audio = display = worst = None
            windows = []
    assert completed == len(bouts) == len(plan["cases"]), "Full bout run is incomplete"
    return dict(
        scope=FULL_BOUT_SCOPE,
        playable_sha256=plan["playable_sha256"],
        sha256=plan["sha256"],
        log=str(path),
        bouts=bouts,
    )


def summarize_late_frames(intervals):
    summary = {}
    for ms in (20, 25):
        count = streak = longest = 0
        for interval in intervals:
            if interval > ms * 1000:
                count += 1
                streak += 1
                longest = max(longest, streak)
            else:
                streak = 0
        summary[f"over_{ms}ms"] = count
        summary[f"longest_over_{ms}ms_streak"] = longest
    return summary


def check_script_coverage(case, expected):
    marks = case.get("script_marks", [])
    projectile_hits = [mark["tick"] for mark in marks if mark["projectile_hit"]]
    coverage = dict.fromkeys(sorted(SCRIPT_COVERAGE), 0)
    coverage["hit_ticks"] = sum(mark["hit"] for mark in marks)
    coverage["projectile_hit_ticks"] = len(projectile_hits)
    for row in case["frames"]:
        jump, camera = row["jump"], row["camera"]
        coverage["jump_frames"] += jump
        coverage["camera_motion_frames"] += camera
        coverage["jump_camera_motion_frames"] += bool(jump and camera)
        # The aftermath window starts on the tick after contact, even when
        # several submissions share a tick or a submission skips a tick.
        prior = bisect_left(projectile_hits, row["tick"])
        if prior and row["tick"] - projectile_hits[prior - 1] <= POST_PROJECTILE_HIT_WINDOW_TICKS:
            coverage["post_projectile_hit_frames"] += 1
            coverage["post_projectile_hit_jump_camera_frames"] += bool(jump and camera)
    for name, minimum in expected.items():
        if coverage[name] < minimum:
            raise ValueError(
                f"Case {case['meta']['case']} expected {name}>={minimum}, observed {coverage[name]}"
            )
    return coverage


def summarize_scanout(observed):
    """Measure movement of the displayed simulation from the first tagged field to the last."""
    ticks = observed.get("ticks", [])
    elapsed = observed.get("elapsed_us", 0)
    if (
        len(ticks) < 2
        or len(ticks) != observed.get("fields")
        or observed.get("missing") != 0
        or elapsed <= 0
        or any(later < earlier for earlier, later in zip(ticks, ticks[1:]))
    ):
        raise ValueError("Incomplete or out-of-order VI scanout capture")
    changed = [a != b for a, b in zip(ticks, ticks[1:])]
    repeated = longest = 0
    for moved in changed:
        repeated = 0 if moved else repeated + 1
        longest = max(longest, repeated)
    return observed | {
        "displayed_tick_changes": sum(changed),
        "displayed_tick_changes_per_second": sum(changed) * 1_000_000 / elapsed,
        "longest_hold_fields": longest + 1,
    }


def analyze(plan, path):
    if plan.get("full_bouts"):
        return analyze_full_bouts(plan, path)
    cases = []
    current = None
    audio = None
    complete = False
    scenes = plan.get("scenes")
    expected_coverage = (plan.get("input_source") or {}).get("expected_coverage")
    loads = {}
    for line in path.read_text(errors="replace").splitlines():
        if any(
            token in line
            for token in ("ASSERTION FAILED", "CPU EXCEPTION", "RDPQ VALIDATION ERROR")
        ):
            raise ValueError(f"Fatal N64 log entry: {line}")
        tag, _, payload = line.partition(" ")
        if tag == "AUDIO":
            audio = dict(re.findall(r"(\w+)=(\S+)", payload))
            continue
        if tag not in (
            "EXPLORE_CASE",
            "EXPLORE_TIME",
            "EXPLORE_CONTEXT",
            "EXPLORE_SCOPES",
            "EXPLORE_LOAD",
            "EXPLORE_SCENE",
            "EXPLORE_MELEE",
            "EXPLORE_SCRIPT_EVENTS",
            "EXPLORE_SCRIPT_MARK",
            "EXPLORE_SCANOUT",
            "EXPLORE_FIELDS",
            "EXPLORE_END",
            "EXPLORE_DONE",
        ):
            continue
        fields = dict(item.split("=", 1) for item in payload.split())
        if tag == "EXPLORE_CASE":
            index = int(fields["case"])
            assert index == len(cases) and current is None
            assert [int(fields[k]) for k in ("stage", "p1", "p2", "seed", "mode")] == plan["cases"][
                index
            ]
            assert int(fields["mask"]) == (
                scenes["scenes"][index].get("cpu_mask", 0)
                if scenes
                else 0
                if fields["stage"] == "9" or plan.get("input_source")
                else 3
                if plan.get("duel")
                else 2
            )
            if scenes:
                scene = scenes["scenes"][index]
                expected = scene.get("expected_hits")
                if expected is not None and int(fields["hits"]) != expected:
                    raise ValueError(
                        f"Scene {scene['name']} expected {expected} hits, observed {fields['hits']}"
                    )
            current = dict(meta=fields, frames=[], context={})
            if audio and audio.get("tick") == fields["tick"]:
                current["audio"] = audio
            audio = None
        elif tag == "EXPLORE_LOAD":
            loads[int(fields["stage"])] = int(fields["us"])
        elif tag == "EXPLORE_SCENE":
            scene = scenes["scenes"][int(fields["case"])]
            # Only scenes that require these events include their counts in the baseline.
            if "danger" not in scene["expect"] and "expected_grounded_combo_hits" not in scene:
                fields.pop("danger", None)
            if (
                "projectile_clash" not in scene["expect"]
                and "expected_projectile_clashes" not in scene
            ):
                fields.pop("projectile_clash", None)
            current["scene"] = {
                "name": scene["name"],
                **{k: int(v) for k, v in fields.items() if k != "case"},
            }
            if int(current["meta"]["failed"]) or int(current["meta"]["tick"]) != scene["ticks"]:
                raise ValueError(f"Scene {scene['name']} ended before tick {scene['ticks']}")
            missing = [event for event in scene["expect"] if not current["scene"].get(event)]
            if missing:
                raise ValueError(f"Scene {scene['name']} did not reach {', '.join(missing)}")
        elif tag == "EXPLORE_MELEE":
            assert fields.pop("case") == current["meta"]["case"] and "melee" not in current
            current["melee"] = {key: int(value) for key, value in fields.items()}
        elif tag == "EXPLORE_SCRIPT_EVENTS":
            assert plan.get("input_source") and "script_events" not in current
            events = {k: int(v) for k, v in fields.items()}
            for key, expected in plan["input_source"].get("expected_events", {}).items():
                if events.get(key) != expected:
                    raise ValueError(
                        f"Case {current['meta']['case']} expected {key}={expected}, "
                        f"observed {events.get(key)}"
                    )
            current["script_events"] = events
        elif tag == "EXPLORE_SCRIPT_MARK":
            assert "script_events" in current
            mark = {k: int(v) for k, v in fields.items()}
            marks = current.setdefault("script_marks", [])
            assert (marks[-1]["tick"] if marks else 0) < mark["tick"] <= plan["ticks"]
            if expected_coverage:
                assert 0 <= mark["projectile_hit"] <= mark["hit"] <= 1
            marks.append(mark)
        elif tag == "EXPLORE_DONE":
            assert int(fields["cases"]) == len(plan["cases"]) == len(cases) and current is None
            complete = True
        elif tag == "EXPLORE_SCANOUT":
            current["scanout"] = {k: int(v) for k, v in fields.items()} | {"ticks": []}
        elif tag == "EXPLORE_FIELDS":
            current["scanout"]["ticks"].extend(int(v) for v in fields["ticks"].split(","))
        elif tag == "EXPLORE_END":
            if plan.get("scanout"):
                current["scanout"] = summarize_scanout(current.get("scanout", {}))
            frames = current["frames"]
            assert bool(plan.get("input_source")) == ("script_events" in current)
            assert fields["case"] == current["meta"]["case"]
            assert len(frames) == int(fields["frames"]) == int(current["meta"]["frames"])
            if scenes:
                scene = scenes["scenes"][int(fields["case"])]
                expected = scene.get("expected_projectile_clashes")
                observed = current.get("scene", {}).get("projectile_clash")
                if expected is not None and observed != expected:
                    observed = "no count" if observed is None else observed
                    raise ValueError(
                        f"Scene {scene['name']} expected {expected} projectile clashes, observed {observed}"
                    )
                expected = scene.get("expected_grounded_combo_hits")
                if expected is not None:
                    melee = current.get("melee", {})
                    observed = melee.get("combo_hits", "no count")
                    if observed != expected:
                        raise ValueError(
                            f"Scene {scene['name']} expected {expected} grounded combo hits, "
                            f"observed {observed}"
                        )
                    if any(
                        melee.get(key) != 0 for key in ("other_hits", "projectile_ticks")
                    ) or any(
                        current.get("scene", {}).get(key) != 0
                        for key in ("fall", "drop", "ultra", "finisher", "result", "danger")
                    ):
                        raise ValueError(f"Scene {scene['name']} left ordinary grounded melee")
            us = [f["us"] for f in frames]
            summary = dict(frames=len(us), **summarize_late_frames(us))
            if len(us) > 1:
                summary.update(
                    fps=len(us) * 1e6 / sum(us),
                    p95_ms=quantiles(us, n=20, method="inclusive")[18] / 1000,
                    over_budget=sum(v > FRAME_BUDGET_US for v in us),
                    excess_budget_ms=sum(max(0, v - FRAME_BUDGET_US) for v in us) / 1000,
                    peak_ms=max(us) / 1000,
                )
            current["summary"] = summary
            if expected_coverage:
                meta = current["meta"]
                if int(meta["failed"]) or int(meta["tick"]) != plan["ticks"]:
                    raise ValueError(
                        f"Script case {meta['case']} ended before tick {plan['ticks']}"
                    )
                current["script_coverage"] = dict(
                    post_projectile_hit_window_ticks=POST_PROJECTILE_HIT_WINDOW_TICKS,
                    **check_script_coverage(current, expected_coverage),
                )
            views = {}
            for row in frames:
                code = row.get("view", 0)
                if not code:
                    continue
                label = ("close", "mid", "far")[(code % 4) - 1] + f"/{code // 4}_airborne"
                bucket = views.setdefault(label, {"frames": 0, "over_budget": 0, "over_20ms": 0})
                bucket["frames"] += 1
                bucket["over_budget"] += row["us"] > FRAME_BUDGET_US
                bucket["over_20ms"] += row["us"] > 20000
            current["views"] = views
            if any("events" in row for row in frames):
                current["event_frames"] = {}
                for flag, label in ((1, "combo_breaker"), (2, "projectile")):
                    event_us = [row["us"] for row in frames if row["events"] & flag]
                    if event_us:
                        current["event_frames"][label] = {
                            "frames": len(event_us),
                            "over_budget": sum(v > FRAME_BUDGET_US for v in event_us),
                            "median_ms": median(event_us) / 1000,
                            "peak_ms": max(event_us) / 1000,
                        }
            for row in sorted(frames, key=lambda r: r["us"], reverse=True)[:8]:
                number = row["f"]
                if number in current["context"]:
                    scopes = current["context"][number]
                    biggest = max(
                        ("cpu", "prepare", "acquire", "draw", "sprite", "hud"),
                        key=lambda k: int(scopes[k]),
                    )
                    current.setdefault("slowest", []).append(
                        {**row, "largest_scope": biggest, "scope_us": int(scopes[biggest])}
                    )
            cases.append(current)
            current = None
        elif tag == "EXPLORE_TIME":
            row = {k: int(v) for k, v in fields.items()}
            assert row["f"] == len(current["frames"])
            if expected_coverage:
                assert row["jump"] in (0, 1) and row["camera"] in (0, 1)
            current["frames"].append(row)
        elif tag == "EXPLORE_SCOPES":
            current.setdefault("scopes", {})[int(fields["f"])] = fields
        else:
            current["context"][int(fields["f"])] = fields
    assert complete, "Sampler log is incomplete"
    assert not scenes or sorted(loads) == sorted(scenes["load_stages"]), (
        "Arena load times are incomplete"
    )
    repeats = {}
    for case in cases:
        m = case["meta"]
        key = tuple(m[k] for k in ("stage", "p1", "p2", "seed"))
        repeats.setdefault(key, []).append(case)
    calibration = []
    for key, pair in repeats.items():
        if len(pair) != 4 or any(c["meta"]["failed"] != "0" or not c["frames"] for c in pair):
            continue
        identity = ("tick", "state", "sound", "events", "hits")
        assert len({tuple(c["meta"][k] for k in identity) for c in pair}) == 1, key
        assert all(c.get("script_events") == pair[0].get("script_events") for c in pair), key
        all_fps = [c["summary"]["fps"] for c in pair]
        frame_ms = [median([f["us"] for f in c["frames"]]) / 1000 for c in pair]
        calibration.append(
            dict(
                stage=key[0],
                fps=all_fps,
                median_frame_ms=frame_ms,
                detail_minus_timing_fps=(all_fps[1] + all_fps[2] - all_fps[0] - all_fps[3]) / 2,
                detail_minus_timing_median_ms=(
                    frame_ms[1] + frame_ms[2] - frame_ms[0] - frame_ms[3]
                )
                / 2,
            )
        )
    hotspots = []
    for c in cases:
        if c["meta"]["failed"] != "0" or not c.get("slowest"):
            continue
        meta = c["meta"]
        summary = c["summary"]
        peak = c["slowest"][0]
        hotspots.append(
            dict(
                case=int(meta["case"]),
                stage=STAGES[int(meta["stage"])],
                fighters=[FIGHTERS[int(meta[k])] for k in ("p1", "p2")],
                seed=int(meta["seed"]),
                peak=peak,
                slow_share=summary["over_20ms"] / summary["frames"],
                fps=summary["fps"],
            )
        )
    hotspots.sort(key=lambda r: (r["slow_share"], r["peak"]["us"]), reverse=True)
    return dict(
        scope=SCOPE,
        frame_budget_us=FRAME_BUDGET_US,
        duel=plan.get("duel", False),
        log=str(path),
        cases=cases,
        loads=loads,
        calibration=calibration,
        hotspots=hotspots,
    )


def run_ares(args):
    out = args.output.resolve()
    plan = json.loads((out / "plan.json").read_text())
    rom = out / ROM_NAME
    assert sha(rom) == plan["sha256"]
    cpu_profile_elf(out, plan)
    timeout = (
        args.timeout
        if args.timeout is not None
        else (45 + 240 * len(plan["cases"]) if plan.get("full_bouts") else 360)
    )
    a = Ares(
        str(rom),
        f"{out.name}-{plan['sha256'][:8]}-{os.getpid()}",
        executable=args.ares,
        run_for_ms=max(600000, int(timeout * 1000)),
    )
    try:
        a.wait("EXPLORE_DONE ", timeout=timeout)
    finally:
        a.close()
    result = analyze_run(plan, a.log_path, out)
    assert sha(rom) == plan["sha256"]
    (out / "ares-results.json").write_text(json.dumps(result, indent=2) + "\n")
    good = (
        result["bouts"]
        if plan.get("full_bouts")
        else [c for c in result["cases"] if c["meta"]["failed"] == "0" and c["frames"]]
    )
    assert good, "No completed measurement"
    (out / "ares-verification.json").write_text(
        json.dumps(
            dict(
                passed=True,
                Ares_only=True,
                sha256=plan["sha256"],
                scope=result["scope"],
                completed=len(good),
                cases=len(plan["cases"]),
                results=str(out / "ares-results.json"),
            ),
            indent=2,
        )
        + "\n"
    )
    print(out / "ares-results.json", f"({len(good)}/{len(plan['cases'])} measured)")


def decode_full_bout_log(path, result):
    from diagnostics.read_playthrough_log import decode

    decoded = decode(path.read_bytes())
    assert decoded["unread_bytes"] == 0
    hotspots = []
    for measured, saved in zip(result["bouts"], decoded["bouts"], strict=True):
        assert saved["bout"] == measured["case"]
        for key in (
            "stage",
            "p1",
            "p2",
            "winner",
            "phase",
            "frames",
            "intervals",
            "elapsed_us",
            "late",
            "peak_us",
        ):
            assert saved[key] == measured[key], (key, saved["bout"])
        assert saved["omitted_events"] == measured["omitted"]
        assert len(saved["events"]) == measured["events"]
        saved["seed"] = measured["seed"]
        min_window_us = saved["bin_width_us"] - saved["bin_width_us"] // 10
        slow_windows = [
            window
            for window in saved["bins"]
            if window["elapsed_us"] >= min_window_us
            and window["intervals"] * 20_000 < window["elapsed_us"]
        ]
        coverage = saved["coverage"]
        if coverage:
            assert [sample["interval_us"] for sample in coverage] == [
                window["peak_us"] for window in slow_windows
            ], saved["bout"]
        hotspots.append(
            dict(
                bout=saved["bout"],
                stage=STAGES[saved["stage"]],
                fighters=[FIGHTERS[saved[key]] for key in ("p1", "p2")],
                fps=saved["fps"],
                late_fraction=saved["late"] / saved["intervals"],
                below_50_windows=len(slow_windows),
                below_50_us=sum(window["elapsed_us"] for window in slow_windows),
                below_50_samples=len(coverage),
                distinct_dips=len(saved["dips"]),
                omitted_dips=saved["omitted_dips"],
                lowest_below_50_fps=min((window["fps"] for window in slow_windows), default=None),
                peak_us=saved["peak_us"],
                slowest=max(saved["peaks"], key=lambda row: row["interval_us"], default=None),
            )
        )
    result["hotspots"] = sorted(
        hotspots, key=lambda row: (row["below_50_us"], row["late_fraction"]), reverse=True
    )
    return decoded


def read_full_bout_sd(options, run, result, power, *, resume=True):
    from hardware.sc64_aux import exchange, resolve_aux_port

    files = {bout["file"] for bout in result["bouts"] if bout["saved"]}
    if len(files) != 1 or not all(bout["saved"] for bout in result["bouts"]):
        raise RuntimeError("The N64 failed to append every bout to the same SD log")
    (file,) = files
    if not re.fullmatch(r"sd:/(?:Killer-Instinct-64-assets/diagnostics/)?KIPA\d{3}\.BIN", file):
        raise ValueError(f"Unexpected diagnostic log path: {file}")
    local = run / Path(file).name
    cart = [str(options.deployer), "-p", options.port, "sd"]
    aux = resolve_aux_port(options.port, options.aux_port) if resume else None

    power.off()
    try:
        for attempt in range(12):
            read = subprocess.run(
                [*cart, "download", file.removeprefix("sd:"), str(local)],
                capture_output=True,
                text=True,
                timeout=60,
            )
            if read.returncode == 0:
                break
            if "locked by the N64 side" not in read.stderr + read.stdout or attempt == 11:
                raise RuntimeError(read.stderr + read.stdout)
            time.sleep(0.5)
    finally:
        if resume:
            power.on()
            for _ in range(3):
                if exchange(aux, "ping", 10)["acknowledged"]:
                    break
            else:
                raise RuntimeError("The N64 did not acknowledge startup after SD readback")
    decoded = decode_full_bout_log(local, result)
    (run / "playthrough.json").write_text(json.dumps(decoded, indent=2) + "\n")
    return str(local)


def gameplay_differences(result, reference, full_bouts):
    fields = ("state", "sound", "tick", "failed", "hits")
    if full_bouts:
        return [
            i
            for i, (a, b) in enumerate(zip(result["bouts"], reference["bouts"], strict=True))
            if any(a[k] != b[k] for k in (*fields, "winner", "fight_ticks"))
        ]
    return [
        i
        for i, (a, b) in enumerate(zip(result["cases"], reference["cases"], strict=True))
        if any(a["meta"][k] != b["meta"][k] for k in fields)
        or a.get("script_events") != b.get("script_events")
    ]


def run_hardware(args):
    from hardware.cartridge_lock import CartridgeLock
    from hardware.console_power import ConsolePower
    from hardware.run_audio_combo_hardware import normalize, stop_debug
    from hardware.upload_summercart import execute, parser, validate

    out = args.output.resolve()
    restore = args.restore.resolve()
    rom = out / ROM_NAME
    plan = json.loads((out / "plan.json").read_text())
    timeout = (
        args.timeout
        if args.timeout is not None
        else (45 + 240 * len(plan["cases"]) if plan.get("full_bouts") else 450)
    )
    assert sha(rom) == plan["sha256"]
    cpu_profile_elf(out, plan)
    reference = json.loads((out / "ares-results.json").read_text())
    run = out / "hardware"
    run.mkdir()

    def upload_options(folder, label, output_hash):
        return parser().parse_args(
            [
                "--rom",
                str(folder / ROM_NAME),
                "--ares-acceptance",
                str(folder / "ares-verification.json"),
                "--expected-sha256",
                output_hash,
                "--output",
                str(run / label),
            ]
        )

    restore_sha = validate(restore / ROM_NAME, restore / "ares-verification.json")
    options = upload_options(out, "upload", plan["sha256"])
    # Only full bouts switch power. Check its settings before uploading.
    power = ConsolePower(options.deployer, options.port) if plan.get("full_bouts") else None
    with CartridgeLock(options.port, "fight sweep"):
        loaded = False
        try:
            execute(options)
            loaded = True
            raw = run / "usb.log"
            with raw.open("w") as log:
                p = subprocess.Popen(
                    [str(options.deployer), "-p", options.port, "debug", "--no-writeback"],
                    stdin=subprocess.PIPE,
                    stdout=log,
                    stderr=subprocess.STDOUT,
                )
                try:
                    end = time.monotonic() + timeout
                    while time.monotonic() < end:
                        capture = normalize(raw.read_text(errors="replace"))
                        if any(
                            e in capture
                            for e in ("ASSERTION FAILED", "CPU EXCEPTION", "RDPQ VALIDATION ERROR")
                        ):
                            raise RuntimeError(capture[-2000:])
                        if re.search(r"^EXPLORE_DONE cases=\d+\n", capture, re.M):
                            break
                        if p.poll() is not None:
                            raise RuntimeError(f"USB debug exited with status {p.returncode}")
                        time.sleep(0.35)
                    else:
                        raise TimeoutError(capture[-2000:])
                finally:
                    stop_debug(p)
            normalized = run / "normalized.log"
            normalized.write_text(normalize(raw.read_text(errors="replace")))
            result = analyze_run(plan, normalized, out)
            result["ares_state_differences"] = gameplay_differences(
                result, reference, plan.get("full_bouts")
            )
            (run / "results.json").write_text(json.dumps(result, indent=2) + "\n")
        finally:
            if loaded:
                execute(upload_options(restore, "restore", restore_sha))
        if plan.get("full_bouts"):
            result["sd_log"] = read_full_bout_sd(options, run, result, power)
            (run / "results.json").write_text(json.dumps(result, indent=2) + "\n")
    print(run / "results.json")


def analyze_log(args):
    out = args.output.resolve()
    plan = json.loads((out / "plan.json").read_text())
    result = analyze_run(plan, args.log.resolve(), out)
    args.report.write_text(json.dumps(result, indent=2) + "\n")


def read_run(folder, platform):
    """Read one measured ROM, or every layout of one build."""
    folders = sorted(folder.glob("layout-*")) or [folder]
    plans = [json.loads((f / "plan.json").read_text()) for f in folders]
    for f, plan in zip(folders, plans):
        if sha(f / ROM_NAME) != plan["sha256"]:
            raise ValueError(f"Diagnostic ROM differs from {f}/plan.json")
    path = "hardware/results.json" if platform == "hardware" else "ares-results.json"
    reports = [json.loads((f / path).read_text()) for f in folders]
    for report in reports:
        report["loads"] = {int(k): v for k, v in report.get("loads", {}).items()}
    return plans[0], reports


def compare_runs(args):
    """Compare identical bounded fight workloads on one measurement platform."""
    plans, summaries = [], []
    for folder in (args.before, args.after):
        plan, reports = read_run(folder, args.platform)
        if plan.get("cpu_sampling"):
            raise ValueError("CPU sample reports are separate from timing comparisons")
        if plan.get("full_bouts"):
            raise ValueError("Comparison requires bounded fight samples")
        plans.append(plan)
        summaries.append(limits.summarize(plan, reports))
    for key in ("cases", "ticks", "duel", "profile", "scenes"):
        if plans[0].get(key) != plans[1].get(key):
            raise ValueError(f"Fight plans differ in {key}")
    if any(
        (p.get("input_source") or {}).get("sha256")
        != (plans[0].get("input_source") or {}).get("sha256")
        for p in plans
    ):
        raise ValueError("Controller scripts differ")
    result = limits.compare(*summaries, args.limits)
    report = dict(
        platform=args.platform,
        limits=args.limits,
        accepted=args.accept,
        playable_roms=[p["playable_sha256"] for p in plans],
        before=summaries[0],
        after=summaries[1],
        **result,
    )
    output = json.dumps(report, indent=2)
    if args.report:
        args.report.write_text(output + "\n")
    else:
        print(output)
    if not limits.passed(result, args.accept, min(s["layouts"] for s in summaries)):
        raise SystemExit(1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    b = sub.add_parser("build")
    b.add_argument("--parent", type=Path, default=ROOT / "build/n64-game")
    b.add_argument("--output", type=Path, required=True)
    b.add_argument("--seed", type=int, default=58981)
    b.add_argument("--ticks", type=int, default=360)
    b.add_argument("--samples", type=int, default=1)
    b.add_argument("--calibrate", type=int, default=2)
    b.add_argument("--stage", type=int, choices=STAGES, action="append")
    b.add_argument(
        "--duel",
        action="store_true",
        help="Use two recovered CPUs with fight audio where supported",
    )
    b.add_argument(
        "--full-bouts",
        action="store_true",
        help="Run each two-CPU matchup from Ready to an ordinary result and save telemetry to SD",
    )
    source = b.add_mutually_exclusive_group()
    source.add_argument("--replay-plan", type=Path)
    source.add_argument(
        "--input-script",
        type=Path,
        help="Replay a JSON stage, p1, p2, and either per-tick inputs or pad runs",
    )
    source.add_argument("--scenes", type=Path, help="Measure the scripted scenes in a JSON file")
    b.add_argument(
        "--case-index", type=int, action="append", help="Select a saved bout, repeat for more bouts"
    )
    b.add_argument(
        "--rebase-replay",
        action="store_true",
        help="Replay saved inputs on a different playable build",
    )
    b.add_argument(
        "--layout-pad",
        type=int,
        action="append",
        metavar="BYTES",
        help="Link the same ROM with this much padding first, in OUTPUT/layout-BYTES. Repeat for more layouts",
    )
    b.add_argument(
        "--profile", action="store_true", help="Time sprite, simulation, AI and audio calls"
    )
    b.add_argument(
        "--sample-cpu",
        type=int,
        nargs=3,
        action="append",
        metavar=("CASE", "FIRST", "LAST"),
        help="Sample CPU instruction addresses at about 180 Hz for inclusive simulation ticks",
    )
    b.add_argument(
        "--frames",
        action="store_true",
        help="Draw every tick once and hash each frame instead of timing it",
    )
    b.add_argument(
        "--scanout",
        action="store_true",
        help="Measure changes in the displayed simulation tick at each video refresh",
    )
    b.add_argument(
        "--dump-frame",
        type=int,
        nargs=2,
        action="append",
        metavar=("CASE", "TICK"),
        help="Also log the pixels of this frame. Repeat for more frames",
    )
    a = sub.add_parser("ares")
    a.add_argument("--output", type=Path, required=True)
    a.add_argument("--ares")
    a.add_argument("--timeout", type=float)
    h = sub.add_parser("hardware")
    h.add_argument("--output", type=Path, required=True)
    h.add_argument("--restore", type=Path, default=ROOT / "build/n64-game")
    h.add_argument("--timeout", type=float)
    r = sub.add_parser("analyze")
    r.add_argument("--output", type=Path, required=True)
    r.add_argument("--log", type=Path, required=True)
    r.add_argument("--report", type=Path, required=True)
    compare = sub.add_parser(
        "compare", help="Compare two sets of bounded fights on the same platform"
    )
    compare.add_argument("--before", type=Path, required=True)
    compare.add_argument("--after", type=Path, required=True)
    compare.add_argument("--platform", choices=("hardware", "ares"), required=True)
    compare.add_argument("--report", type=Path)
    compare.add_argument(
        "--limits",
        choices=limits.LIMITS,
        default="parent",
        help="Allowances against the parent commit, or over a whole phase",
    )
    compare.add_argument(
        "--accept",
        metavar="REASON",
        help="Allow slower timing and record why. Gameplay must still match",
    )
    args = parser.parse_args()
    {
        "build": build,
        "ares": run_ares,
        "hardware": run_hardware,
        "analyze": analyze_log,
        "compare": compare_runs,
    }[args.command](args)


if __name__ == "__main__":
    main()
