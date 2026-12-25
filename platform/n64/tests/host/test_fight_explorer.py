#!/usr/bin/env python3
"""Check the fight explorer's build inputs and report contract without a ROM."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

N64 = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(N64 / "tools"))
import explore_fight_performance as explorer
import fight_performance_limits as limits
import report_fight_discovery as discovery
import report_size
import verify_performance

CASE = [3, 0, 1, 11, 1]
HEAD = (
    "EXPLORE_CASE case=0 stage=3 p1=0 p2=1 seed=11 mode=1 mask=2 tick=90 frames=2 "
    "state=00000001 sound=00000002 events=3 hits=4 failed=0"
)
ROWS = [
    "AUDIO frame=2 tick=90 gaps=0",
    HEAD,
    "EXPLORE_TIME f=0 tick=60 vi=1 us=16000 view=1",
    "EXPLORE_TIME f=1 tick=61 vi=1 us=21000 view=2",
    "EXPLORE_CONTEXT f=1 cpu=1 prepare=2 acquire=3 draw=9 sprite=5 hud=6",
    "EXPLORE_END case=0 frames=2",
    "EXPLORE_DONE cases=1",
]


class FightExplorer(unittest.TestCase):
    def analyze(self, rows, **plan):
        with tempfile.TemporaryDirectory() as folder:
            log = Path(folder) / "log"
            log.write_text("\n".join(rows) + "\n")
            return explorer.analyze(dict(cases=[CASE], ticks=90, duel=False) | plan, log)

    def test_report_meaning(self):
        (case,) = self.analyze(ROWS)["cases"]
        self.assertEqual(case["audio"]["gaps"], "0")
        self.assertEqual((case["summary"]["frames"], case["summary"]["over_20ms"]), (2, 1))
        self.assertEqual(case["slowest"][0]["largest_scope"], "draw")

    def test_cpu_sampling_ranges_are_disjoint_and_bounded_per_case(self):
        ranges, slots = explorer.cpu_sample_ranges([(1, 15, 20), (0, 20, 79), (0, 1, 19)], 2, 90)
        self.assertEqual(ranges, [(0, 1, 19), (0, 20, 79), (1, 15, 20)])
        self.assertEqual(slots, 2)
        for bad in (
            [(2, 1, 2)],
            [(0, 1, 61)],
            [(0, 80, 90)],
            [(0, 1, 6), (0, 6, 8)],
            [(0, i, i) for i in range(1, 6)],
        ):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, "CPU sampling"):
                explorer.cpu_sample_ranges(bad, 2, 90)

    def test_cpu_sampling_rejects_gaps_and_relinked_elf(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder)
            elf = out / explorer.ELF_NAME
            elf.write_bytes(b"linked diagnostic")
            log = out / "log"
            config = dict(
                id="test", period_us=5500, ranges=[[0, 60, 61]], elf_sha256=explorer.sha(elf)
            )
            marker = "EXPLORE_CPU_ID id=test period_us=5500"
            window = "EXPLORE_CPU_WINDOW case=0 first=60 last=61 count=3 lost=0 gaps=0 complete=1"
            first = "EXPLORE_CPU_PCS offset=0 pcs=8000000c,80000010"
            last = "EXPLORE_CPU_PCS offset=2 pcs=8000000c"
            for bad in (
                [marker, window, first],
                [marker, window, first, last.replace("offset=2", "offset=3")],
                [marker, window.replace("lost=0", "lost=1"), first, last],
                [marker, window.replace("gaps=0", "gaps=1"), first, last],
                [marker, window.replace("complete=1", "complete=0"), first, last],
                [marker.replace("id=test", "id=other"), window, first, last],
            ):
                log.write_text("\n".join(bad))
                with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, "CPU sampl"):
                    explorer.read_cpu_samples(log, config)
            log.write_text("\n".join([marker, window, first, last, *ROWS]))
            plan = dict(cases=[CASE], ticks=90, duel=False, cpu_sampling=config)
            symbols = {0x8000000C: ("draw", "draw.c:1"), 0x80000010: ("wait", "wait.c:2")}
            with patch.object(explorer, "cpu_symbols", return_value=symbols) as symbolize:
                (sample,) = explorer.analyze_run(plan, log, out)["cpu_sampling"]["windows"]
                symbolize.assert_called_once_with(elf, set(symbols))
            self.assertEqual(
                sample["routines"], [dict(name="draw", count=2), dict(name="wait", count=1)]
            )
            elf.write_bytes(b"replacement")
            with self.assertRaisesRegex(ValueError, "exact ELF"):
                explorer.analyze_run(plan, log, out)

    def test_repeated_tick_counts_once_for_distinct_cadence(self):
        frames = [dict(tick=tick, us=20_000, vi=1) for tick in (60, 60, 62)]
        result = discovery.bounded_metrics(frames)
        self.assertEqual(result["fps"], 50)
        self.assertEqual(result["distinct_simulation_ticks"], 2)
        self.assertEqual(result["repeated_tick_submissions"], 1)
        self.assertAlmostEqual(result["distinct_ticks_per_second"], 2 / 0.06)

    def test_scanout_counts_fields_and_tick_changes(self):
        rows = ROWS.copy()
        insert = rows.index("EXPLORE_END case=0 frames=2")
        rows[insert:insert] = [
            "EXPLORE_SCANOUT fields=5 missing=0 elapsed_us=80000",
            "EXPLORE_FIELDS ticks=60,60,60",
            "EXPLORE_FIELDS ticks=62,63",
        ]
        scan = self.analyze(rows, scanout=True)["cases"][0]["scanout"]
        self.assertEqual(scan["displayed_tick_changes_per_second"], 25)
        self.assertEqual(scan["longest_hold_fields"], 3)
        self.assertEqual(scan["ticks"], [60, 60, 60, 62, 63])
        for key, value in (
            ("missing", 1),
            ("elapsed_us", 0),
            ("fields", 8),
            ("ticks", [2, 1, 3, 4, 5]),
        ):
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "scanout"):
                explorer.summarize_scanout(scan | {key: value})
        with self.assertRaisesRegex(ValueError, "scanout"):
            self.analyze(ROWS, scanout=True)

    def test_full_scanout_preserves_partial_windows_and_measured_time(self):
        header = dict(fields=123, missing=0, longest_hold=3, first_tick=10)
        rows = [
            dict(fields=60, changes=50, end_tick=72, elapsed_us=1_002_000),
            dict(fields=60, changes=52, end_tick=133, elapsed_us=1_002_000),
            dict(fields=2, changes=0, end_tick=133, elapsed_us=33_400),
        ]
        result = explorer.summarize_full_scanout(header, rows)
        self.assertEqual((result["complete_windows"], result["windows_below_50"]), (2, 1))
        self.assertEqual(result["slowest_complete_window"]["first_tick"], 10)
        self.assertEqual(result["windows"][-1]["first_tick"], 133)
        self.assertAlmostEqual(result["displayed_tick_changes_per_second"], 102 / 2.0374)
        for bad in ({"missing": 1}, {"fields": 124}):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, "scanout"):
                explorer.summarize_full_scanout(header | bad, rows)
        for bad in ({"fields": 59}, {"changes": 61}, {"end_tick": 30}, {"elapsed_us": 0}):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, "scanout"):
                explorer.summarize_full_scanout(header, [rows[0] | bad, *rows[1:]])

    def test_full_scanout_retains_the_first_slowest_complete_window(self):
        ticks = [10 + round(i * 50 / 60) for i in range(61)]
        header = dict(fields=123, missing=0, longest_hold=3, first_tick=10)
        windows = [
            dict(fields=60, changes=50, end_tick=60, elapsed_us=1_000_000),
            dict(fields=60, changes=50, end_tick=110, elapsed_us=1_000_000),
            dict(fields=2, changes=0, end_tick=110, elapsed_us=33_400),
        ]
        result = explorer.summarize_full_scanout(header, windows, (0, ticks), require_worst=True)
        self.assertEqual(result["slowest_complete_window"]["ticks"], ticks)
        self.assertNotIn("ticks", result["windows"][0])
        with self.assertRaisesRegex(ValueError, "Missing worst"):
            explorer.summarize_full_scanout(header, windows, require_worst=True)
        for bad in (
            (1, [tick + 50 for tick in ticks]),
            (2, [110] * 61),
            (0, ticks[1:]),
            (0, [11, *ticks[1:]]),
            (0, [*ticks[:15], 10, *ticks[16:]]),
            (0, [ticks[0], ticks[0], *ticks[2:]]),
        ):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, "worst.*scanout"):
                explorer.summarize_full_scanout(header, windows, bad)
        windows[1]["elapsed_us"] += 1
        second = [tick + 50 for tick in ticks]
        result = explorer.summarize_full_scanout(header, windows, (1, second))
        self.assertEqual(result["slowest_complete_window"]["ticks"], second)
        partial = explorer.summarize_full_scanout(
            header | {"fields": 3, "first_tick": 110}, windows[-1:], require_worst=True
        )
        self.assertIsNone(partial["slowest_complete_window"])

    def test_full_scanout_distinguishes_a_held_buffer_from_a_redrawn_tick(self):
        header = dict(fields=61, missing=0, longest_hold=3, first_tick=10)
        row = dict(fields=60, changes=38, end_tick=69, elapsed_us=1_002_900)
        counts = dict(submits=41, repeat_submits=2, repeat_swaps=2)
        result = explorer.summarize_full_scanout(header, [row | counts], require_submits=True)
        self.assertEqual(result["slowest_complete_window"]["repeat_swaps"], 2)
        for invalid in (
            {},
            {"submits": 41},
            counts | {"repeat_swaps": 23},
            counts | {"repeat_submits": 42},
            counts | {"submits": 60},
        ):
            with self.subTest(invalid=invalid), self.assertRaisesRegex(ValueError, "presentation"):
                explorer.summarize_full_scanout(header, [row | invalid], require_submits=True)

    def test_full_scanout_parses_the_worst_window_from_the_log(self):
        encoded = ",".join(str(tick) for tick in range(10, 71))
        worst = f"FULL_DISPLAY_WORST window=0 ticks={encoded}"
        rows = [
            "FULL_DISPLAY case=0 fields=61 missing=0 first_tick=10 longest_hold=1",
            "FULL_DISPLAY_WINDOW fields=60 changes=60 end_tick=70 elapsed_us=1002000",
            worst,
            "AUDIO tick=72 gaps=0",
            "FULL_BOUT case=0 stage=3 p1=0 p2=1 seed=11 mask=3 phase=4 failed=0 "
            "defeated=1 tick=72 intervals=60 elapsed_us=1002000 events=6",
            "EXPLORE_DONE cases=1",
        ]
        plan = dict(full_bouts=True, scanout=True, playable_sha256="a", sha256="b")
        (case,) = self.analyze(rows, **plan, full_scanout_ticks=True)["bouts"]
        self.assertEqual(case["scanout"]["slowest_complete_window"]["ticks"], list(range(10, 71)))
        old_rows = [row for row in rows if row != worst]
        (case,) = self.analyze(old_rows, **plan)["bouts"]
        self.assertNotIn("ticks", case["scanout"]["slowest_complete_window"])
        with self.assertRaisesRegex(ValueError, "Missing worst"):
            self.analyze(old_rows, **plan, full_scanout_ticks=True)
        with self.assertRaisesRegex(ValueError, "Misordered worst"):
            self.analyze([*rows[:3], worst, *rows[3:]], **plan)

    def test_slowest_display_window_uses_observed_changes(self):
        self.assertIsNone(discovery.slowest_display_window(list(range(60))))
        self.assertEqual(
            discovery.slowest_display_window(list(range(4)) + [8] * 61),
            dict(new_ticks=0, first_field=4, first_tick=8, last_tick=8),
        )
        self.assertEqual(discovery.slowest_display_window(list(range(0, 122, 2)))["new_ticks"], 60)

    def test_display_report_weights_bouts_and_excludes_partial_slow_windows(self):
        def scan(windows):
            first = 10
            rows = []
            for fields, changes in windows:
                first += changes
                rows.append(
                    dict(fields=fields, changes=changes, end_tick=first, elapsed_us=fields * 16_700)
                )
            return explorer.summarize_full_scanout(
                dict(
                    fields=sum(w["fields"] for w in rows) + 1,
                    missing=0,
                    longest_hold=3,
                    first_tick=10,
                ),
                rows,
            )

        old, new = scan([(60, 48), (30, 3)]), scan([(60, 60)])
        totals = discovery.full_display_totals([old, new])
        self.assertEqual(totals["windows_below_50"], 1)
        self.assertEqual(totals["time_below_50_us"], 1_002_000)
        self.assertEqual(totals["judged_us"], 2_004_000)
        self.assertAlmostEqual(totals["displayed_tick_changes_per_second"], 111 / 2.505)
        plan = {"full_bouts": True}
        row = {"case": 0, "gameplay": {"state": "abc"}}
        before = (plan, {}, [row | {"scanout": old}])
        after = (plan, {}, [row | {"scanout": new}])
        delta = discovery.compare([before, after])[0]["display_change"]
        self.assertEqual(delta["time_below_50_us"], -1_002_000)
        self.assertAlmostEqual(delta["displayed_tick_changes_per_second"], 60 / 1.002 - 51 / 1.503)
        self.assertNotIn("display_change", discovery.compare([before, (plan, {}, [row])])[0])

    def test_late_frame_thresholds_and_streak_breaks(self):
        self.assertEqual(
            explorer.summarize_late_frames(
                [25001, 25100, 25000, 20000, 20900, 26000, 27000, 28000]
            ),
            dict(over_20ms=7, longest_over_20ms_streak=4, over_25ms=5, longest_over_25ms_streak=3),
        )

    def test_script_coverage_requires_jump_and_camera_motion_on_same_post_hit_frame(self):
        header = (
            HEAD.replace("mask=2", "mask=0")
            .replace("tick=90", "tick=110")
            .replace("frames=2", "frames=6")
        )
        rows = [
            header,
            "EXPLORE_SCRIPT_EVENTS hits=2",
            "EXPLORE_SCRIPT_MARK tick=60 p1_launch=0 p2_launch=0 hit=1 projectile_hit=1",
            "EXPLORE_SCRIPT_MARK tick=89 p1_launch=0 p2_launch=0 hit=1 projectile_hit=0",
            "EXPLORE_TIME f=0 tick=60 vi=1 us=16000 view=5 jump=1 camera=1",
            "EXPLORE_TIME f=1 tick=61 vi=1 us=16000 view=5 jump=1 camera=0",
            "EXPLORE_TIME f=2 tick=62 vi=1 us=16000 view=1 jump=0 camera=1",
            "EXPLORE_TIME f=3 tick=63 vi=1 us=16000 view=5 jump=1 camera=1",
            "EXPLORE_TIME f=4 tick=108 vi=1 us=16000 view=5 jump=1 camera=1",
            "EXPLORE_TIME f=5 tick=109 vi=1 us=16000 view=5 jump=1 camera=1",
            "EXPLORE_END case=0 frames=6",
            "EXPLORE_DONE cases=1",
        ]
        overlap = "post_projectile_hit_jump_camera_frames"
        expected = {"hit_ticks": 2, "projectile_hit_ticks": 1, overlap: 2}
        (case,) = self.analyze(rows, ticks=110, input_source=dict(expected_coverage=expected))[
            "cases"
        ]
        self.assertEqual(case["script_coverage"]["post_projectile_hit_frames"], 4)
        self.assertEqual(case["script_coverage"][overlap], 2)
        with self.assertRaisesRegex(ValueError, f"{overlap}>=3, observed 2"):
            self.analyze(
                rows, ticks=110, input_source=dict(expected_coverage=expected | {overlap: 3})
            )
        with self.assertRaisesRegex(ValueError, "ended before tick 111"):
            self.analyze(rows, ticks=111, input_source=dict(expected_coverage=expected))

    def test_input_scripts_accept_pad_runs_and_existing_per_tick_arrays(self):
        folder = verify_performance.PERFORMANCE
        _, inputs = explorer.load_input_script(folder / "warehouse-fireball-pressure.json")
        _, legacy = explorer.load_input_script(folder / "warehouse-fireball-jump.json")
        self.assertEqual(inputs[:262], legacy[:262])
        self.assertTrue(any(player_two for _, player_two in inputs))
        with tempfile.TemporaryDirectory() as folder:
            file = Path(folder) / "too-long.json"
            file.write_text(json.dumps(dict(stage=15, p1=1, p2=0, pads=[[600, 0, 0], [1, 0, 0]])))
            with self.assertRaisesRegex(ValueError, "totaling 90"):
                explorer.load_input_script(file)

    def test_incomplete_and_fatal_logs_are_rejected(self):
        with self.assertRaises(AssertionError):
            self.analyze(ROWS[:-1])
        with self.assertRaises(AssertionError):
            self.analyze([row for row in ROWS if "f=0 " not in row])
        with self.assertRaises(AssertionError):
            self.analyze([row.replace("seed=11", "seed=12") for row in ROWS])
        with self.assertRaises(ValueError):
            self.analyze(["ASSERTION FAILED: x", *ROWS])

    def test_plan_is_seeded(self):
        first = explorer.plan(58981, 1, None, 2, False)
        self.assertEqual(first, explorer.plan(58981, 1, None, 2, False))
        self.assertNotEqual(first, explorer.plan(58982, 1, None, 2, False))
        self.assertEqual([case[4] for case in first[:8]], [0, 1, 1, 0] * 2)

    def test_profiled_calls_exist(self):
        self.assertEqual(len(explorer.PROFILED), 13)
        sources = "\n".join(
            path.read_text(errors="replace")
            for folder in ("core", "runtime", "platform/n64/src")
            for path in (N64.parents[1] / folder).rglob("*")
            if path.suffix in (".c", ".cpp")
        )
        for name in explorer.PROFILED:
            self.assertIn(f"{name}(", sources)

    def test_diagnostics_do_not_copy_game_sources(self):
        for tool in ("explore_fight_performance.py", "hardware/run_cart64_versus_hardware.py"):
            text = (N64 / "tools" / tool).read_text()
            self.assertNotIn('main.c").read_text', text)
            self.assertNotIn(".replace(old", text)

    def test_scene_event_must_happen(self):
        scene = dict(name="a", ticks=90, expect=["fall"], cpu_mask=2)
        plan = dict(cases=[CASE], ticks=90, scenes=dict(scenes=[scene], load_stages=[3]))
        for seen in (0, 5):
            rows = [
                "EXPLORE_LOAD stage=3 us=7",
                *ROWS[:2],
                f"EXPLORE_SCENE case=0 fall={seen}",
                *ROWS[2:],
            ]
            with tempfile.TemporaryDirectory() as folder:
                log = Path(folder) / "log"
                log.write_text("\n".join(rows) + "\n")
                if seen:
                    self.assertEqual(explorer.analyze(plan, log)["cases"][0]["scene"]["fall"], 5)
                else:
                    with self.assertRaisesRegex(ValueError, "did not reach fall"):
                        explorer.analyze(plan, log)

    def test_scene_hits_are_checked_against_completed_gameplay(self):
        scene = dict(name="contact", ticks=90, expect=[], expected_hits=4, cpu_mask=2)
        rows = [*ROWS[:2], "EXPLORE_SCENE case=0", *ROWS[2:]]
        (case,) = self.analyze(rows, scenes=dict(scenes=[scene], load_stages=[]))["cases"]
        self.assertEqual(case["meta"]["hits"], "4")
        rows[1] = HEAD.replace("hits=4", "hits=0")
        with self.assertRaisesRegex(ValueError, "contact expected 4 hits, observed 0"):
            self.analyze(rows[:2] + rows[3:], scenes=dict(scenes=[scene], load_stages=[]))

    def test_shockwave_deck_shares_the_same_contact_script(self):
        path = verify_performance.PERFORMANCE / "glacius-shockwave.json"
        source, cases, _, _ = explorer.load_scenes(path)
        self.assertEqual([case[0] for case in cases], [8, 6, 7, 9, 5, 20, 11])
        defaults = json.loads(path.read_text())["defaults"]
        for scene in source["scenes"]:
            self.assertEqual(scene["expected_hits"], 1)
            self.assertEqual(scene["pads"], defaults["pads"])

    def test_dueling_projectiles_covers_every_arena_with_the_same_inputs(self):
        path = verify_performance.PERFORMANCE / "dueling-projectiles.json"
        source, cases, _, _ = explorer.load_scenes(path)
        defaults = json.loads(path.read_text())["defaults"]
        self.assertEqual(sorted(case[0] for case in cases), sorted(explorer.STAGES))
        for scene in source["scenes"]:
            with self.subTest(stage=scene["stage"]):
                self.assertEqual((scene["p1"], scene["p2"], scene.get("cpu_mask", 0)), (6, 5, 0))
                self.assertEqual(scene["pads"], defaults["pads"])
                self.assertEqual(scene["expected_hits"], int(scene["stage"] == 9))
                self.assertEqual(scene["expected_projectile_clashes"], int(scene["stage"] != 9))

    def test_legacy_scene_projectile_clash_requires_any_positive_count(self):
        scene = dict(
            name="contact", ticks=90, expect=["projectile_clash"], cpu_mask=2, expected_hits=0
        )
        plan = dict(scenes=dict(scenes=[scene], load_stages=[]))
        rows = [ROWS[0], HEAD.replace("hits=4", "hits=0"), "EXPLORE_SCENE case=0", *ROWS[2:]]
        for observed in ("", " projectile_clash=0"):
            with self.assertRaisesRegex(ValueError, "did not reach projectile_clash"):
                self.analyze(rows[:2] + [rows[2] + observed] + rows[3:], **plan)
        rows[2] += " projectile_clash=2"
        (case,) = self.analyze(rows, **plan)["cases"]
        self.assertEqual(case["scene"]["projectile_clash"], 2)
        with self.assertRaisesRegex(ValueError, "expected 0 hits, observed 4"):
            self.analyze([rows[0], HEAD, *rows[2:]], **plan)

    def test_scene_exact_projectile_count_requires_telemetry_even_when_zero(self):
        for expected in (0, 1):
            scene = dict(
                name="contact",
                ticks=90,
                expect=[],
                cpu_mask=2,
                expected_projectile_clashes=expected,
            )
            plan = dict(scenes=dict(scenes=[scene], load_stages=[]))
            row = "EXPLORE_SCENE case=0"
            (case,) = self.analyze(
                [*ROWS[:2], f"{row} projectile_clash={expected}", *ROWS[2:]], **plan
            )["cases"]
            self.assertEqual(case["scene"]["projectile_clash"], expected)
            for missing in ([], [row]):
                with self.assertRaisesRegex(
                    ValueError, f"expected {expected} projectile clashes, observed no count"
                ):
                    self.analyze([*ROWS[:2], *missing, *ROWS[2:]], **plan)
            for wrong in (1 - expected, 2):
                with self.assertRaisesRegex(
                    ValueError, f"expected {expected} projectile clashes, observed {wrong}"
                ):
                    self.analyze([*ROWS[:2], f"{row} projectile_clash={wrong}", *ROWS[2:]], **plan)

    def test_scene_projectile_clash_expectation_must_be_a_nonnegative_integer(self):
        scene = dict(name="contact", stage=3, p1=0, p2=1, ticks=90, expect=[])
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "scenes.json"
            for bad in (-1, False, None, 1.5, "1"):
                with (
                    self.subTest(bad=bad),
                    self.assertRaisesRegex(ValueError, "Invalid scene contact"),
                ):
                    path.write_text(
                        json.dumps(dict(scenes=[scene | {"expected_projectile_clashes": bad}]))
                    )
                    explorer.load_scenes(path)

    def test_grounded_melee_checks_real_combo_and_excludes_other_combat(self):
        scene = dict(
            name="melee", ticks=90, expect=[], expected_hits=3, expected_grounded_combo_hits=3
        )
        plan = dict(scenes=dict(scenes=[scene], load_stages=[]))
        summary = "EXPLORE_SCENE case=0 fall=0 drop=0 ultra=0 finisher=0 result=0 danger=0"
        melee = (
            "EXPLORE_MELEE case=0 combo_hits=3 first_hit=41 last_hit=65 "
            "other_hits=0 projectile_ticks=0"
        )
        head = HEAD.replace("mask=2", "mask=0").replace("hits=4", "hits=3")
        rows = [ROWS[0], head, summary, melee, *ROWS[2:]]
        (case,) = self.analyze(rows, **plan)["cases"]
        self.assertEqual(case["melee"]["combo_hits"], 3)
        with self.assertRaisesRegex(
            ValueError, "expected 3 grounded combo hits, observed no count"
        ):
            self.analyze([*rows[:3], *rows[4:]], **plan)
        with self.assertRaisesRegex(ValueError, "expected 3 grounded combo hits, observed 1"):
            self.analyze(
                [*rows[:3], melee.replace("combo_hits=3", "combo_hits=1"), *rows[4:]], **plan
            )
        for index, field in ((2, "finisher"), (3, "other_hits"), (3, "projectile_ticks")):
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, "left ordinary"):
                changed = rows.copy()
                changed[index] = changed[index].replace(f"{field}=0", f"{field}=1")
                self.analyze(changed, **plan)
        scene.update(expected_hits=0, expected_grounded_combo_hits=0)
        rows[1] = head.replace("hits=3", "hits=0")
        rows[3] = melee.replace(
            "combo_hits=3 first_hit=41 last_hit=65", "combo_hits=0 first_hit=0 last_hit=0"
        )
        (case,) = self.analyze(rows, **plan)["cases"]
        self.assertEqual(case["melee"]["combo_hits"], 0)

    def test_grounded_melee_deck_keeps_both_pads_and_only_changes_control_distance(self):
        source, cases, *_ = explorer.load_scenes(
            verify_performance.PERFORMANCE / "grounded-melee.json"
        )
        self.assertEqual([case[0] for case in cases], [1, 7, 20, 1])
        first, *_, control = source["scenes"]
        self.assertGreater(control["distance_q8"], first["distance_q8"])
        for scene in source["scenes"]:
            self.assertEqual(scene["pads"], first["pads"])
            self.assertTrue(any(pad[2] for pad in scene["pads"]))
            self.assertFalse(
                any(scene.get(key) for key in ("cpu_mask", "life_q8", "danger", "depleted"))
            )
            expected = 0 if scene is control else 3
            self.assertEqual(scene["expected_grounded_combo_hits"], expected)
            self.assertEqual(scene["expected_hits"], expected)

    def test_scene_hit_count_must_match(self):
        scene = dict(name="a", ticks=90, expect=[], cpu_mask=2, expected_hits=4)
        plan = dict(cases=[CASE], ticks=90, scenes=dict(scenes=[scene], load_stages=[]))
        rows = [*ROWS[:2], "EXPLORE_SCENE case=0", *ROWS[2:]]
        with tempfile.TemporaryDirectory() as folder:
            log = Path(folder) / "log"
            log.write_text("\n".join(rows) + "\n")
            self.assertEqual(explorer.analyze(plan, log)["cases"][0]["meta"]["hits"], "4")
            scene["expected_hits"] = 6
            with self.assertRaisesRegex(ValueError, "expected 6 hits, observed 4"):
                explorer.analyze(plan, log)

    def test_tracked_scenes_and_baselines(self):
        source, cases, *_ = explorer.load_scenes(verify_performance.PERFORMANCE / "scenes.json")
        baseline = json.loads(verify_performance.BASELINE.read_text())
        self.assertEqual([row["case"] for row in baseline["suites"]["scenes"]["cases"]], cases)
        self.assertEqual(
            [row["name"] for row in baseline["suites"]["scenes"]["cases"]],
            [scene["name"] for scene in source["scenes"]],
        )
        self.assertEqual(baseline["suites"]["scenes"]["layouts"], limits.LAYOUTS)
        self.assertLessEqual(
            set(report_size.MEASURES), set(json.loads(report_size.BASELINE.read_text()))
        )


class FullFightDisplayReport(unittest.TestCase):
    def test_retained_actions_follow_displayed_tick_bounds(self):
        def window(first, last, rate, fields=60):
            return dict(first_tick=first, end_tick=last, fps=rate, fields=fields)

        scanout = {
            "windows": [
                window(100, 160, 49),
                window(160, 220, 50),
                window(220, 280, 39),
                window(280, 285, 32, fields=5),
            ]
        }
        at_edge = dict(tick=160, interval_us=40_000, p2_action=76)
        saved = dict(
            events=[dict(tick=110, interval_us=0)],
            peaks=[dict(tick=120, interval_us=30_000)],
            coverage=[at_edge, dict(tick=161, interval_us=45_000)],
        )
        first, second = discovery.slow_display_windows(scanout, saved, {"case": 1})
        self.assertEqual(first["longest_retained_submission"], at_edge)
        self.assertEqual(second["window_index"], 2)
        self.assertIsNone(second["longest_retained_submission"])
        self.assertEqual(first["case"], 1)
        self.assertIsNone(
            discovery.slow_display_windows(scanout, None, {})[0]["longest_retained_submission"]
        )


class Limits(unittest.TestCase):
    def run_of(self, **changes):
        timing = dict(fps=58.0, p95_ms=20.0, peak_ms=30.0) | {
            k: v for k, v in changes.items() if k in limits.TIMING
        }
        meta = dict(
            stage="3",
            p1="0",
            p2="1",
            seed="11",
            mode="1",
            mask="2",
            tick="90",
            failed="0",
            state=changes.get("state", "a"),
            sound="b",
            events="3",
            hits="4",
        )
        return dict(
            cases=[dict(meta=meta, summary=timing, audio=dict(gaps=str(changes.get("gaps", 0))))],
            loads={3: changes.get("load", 1000)},
        )

    def compare(self, *after, kind="parent"):
        plan = dict(cases=[CASE], ticks=90)
        return limits.compare(
            limits.summarize(plan, [self.run_of()] * len(after)),
            limits.summarize(plan, list(after)),
            kind,
        )

    def test_limits(self):
        self.assertEqual(self.compare(self.run_of(fps=57.8))["violations"], [])
        self.assertEqual(
            self.compare(self.run_of(fps=60, p95_ms=10, peak_ms=10, load=1))["violations"], []
        )
        for change in (
            dict(fps=57.7),
            dict(p95_ms=20.5),
            dict(peak_ms=31.5),
            dict(gaps=1),
            dict(load=1100),
        ):
            self.assertTrue(self.compare(self.run_of(**change))["violations"], change)
        self.assertEqual(self.compare(self.run_of(fps=57.6), kind="cumulative")["violations"], [])
        self.assertTrue(self.compare(self.run_of(fps=57.4), kind="cumulative")["violations"])

    def test_layouts_are_averaged_but_gameplay_must_agree(self):
        self.assertEqual(self.compare(self.run_of(fps=57), self.run_of(fps=59))["violations"], [])
        with self.assertRaisesRegex(ValueError, "link layout"):
            self.compare(self.run_of(), self.run_of(state="c"))

    def test_a_reason_covers_timing_and_never_gameplay(self):
        slower, changed = self.compare(self.run_of(fps=50)), self.compare(self.run_of(state="c"))
        self.assertFalse(limits.passed(slower, None, limits.LAYOUTS))
        self.assertTrue(limits.passed(slower, "why", limits.LAYOUTS))
        self.assertFalse(limits.passed(changed, "why", limits.LAYOUTS))
        with self.assertRaises(ValueError):
            limits.passed(slower, " ", limits.LAYOUTS)

    def test_size_growth(self):
        baseline = dict(rom_bytes=10, program_bytes=10, boot_heap_free=10)
        grew = lambda **now: [
            row["key"] for row in report_size.compare(baseline | now, baseline) if row["grew"]
        ]
        self.assertEqual(grew(rom_bytes=9, boot_heap_free=11), [])
        self.assertEqual(grew(rom_bytes=11, program_bytes=11, boot_heap_free=9), list(baseline))

    def test_size_limits(self):
        fits = dict(
            rom_bytes=report_size.MENU_ROM_LIMIT, boot_heap_free=report_size.BOOT_HEAP_FLOOR
        )
        self.assertEqual(report_size.limits(fits), [])
        self.assertEqual(len(report_size.limits(fits | dict(rom_bytes=fits["rom_bytes"] + 1))), 1)
        low = fits | dict(boot_heap_free=fits["boot_heap_free"] - 1)
        self.assertEqual(len(report_size.limits(low)), 1)


class BuildConfiguration(unittest.TestCase):
    MAKE = shutil.which("gmake") or shutil.which("make")

    def test_outputs_inside_the_checkout_share_a_configuration(self):
        version = subprocess.run([self.MAKE, "--version"], capture_output=True, text=True).stdout
        if int(version.split("Make ")[1].split(".")[0]) < 4:
            self.skipTest("GNU Make 4 is not installed")
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder).resolve()
            env = {k: v for k, v in os.environ.items() if not k.startswith(("MAKE", "MFLAGS"))}
            for name, parent in (("game", ""), ("diagnostic", root / "build/game")):
                out = root / "build" / name
                out.mkdir(parents=True)
                (out / "Makefile").write_text(
                    f"ROOT := {root}\nPLAYABLE_PARENT := {parent}\nOBJECTS := main.o\nROM := rom\n"
                    "N64_CFLAGS := -I$(CURDIR)/dcs -I$(ROOT)/core\nmain.o rom.elf:\n.DEFAULT_GOAL := done\n"
                    f"done:\n\t@:\ninclude {N64}/mk/build_config.mk\n"
                )
                run = subprocess.run(
                    [self.MAKE, "-C", out], capture_output=True, text=True, env=env
                )
                self.assertEqual(run.returncode, 0, run.stderr)
            self.assertIn("-I@OUT@/dcs -I@ROOT@/core", (out / "build-config.txt").read_text())


if __name__ == "__main__":
    unittest.main()
