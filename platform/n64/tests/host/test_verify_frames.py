#!/usr/bin/env python3
"""Check how recorded frames are read, compared and written as images, without a ROM."""

import json
from pathlib import Path
import struct
import sys
import unittest
import zlib

N64 = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(N64 / "tools"))
import verify_frames as frames

PLAN = dict(cases=[[3, 0, 1, 11, 1], [6, 2, 3, 12, 1]], ticks=2, scenes=None)
NAMES = [
    "Mountain Temple: fight, Combo against Fulgore",
    "Castle Rooftop: fight, Sabrewulf against Jago",
]


def report(failed="0"):
    return dict(
        cases=[
            dict(meta=dict(stage=str(case[0]), state="0000000a", failed=failed))
            for case in PLAN["cases"]
        ]
    )


def log(*cases):
    return [
        line
        for ticks in cases
        for line in [
            f"KI_FRAME_CHECK tick={t} scroll=1 a0=1,2 fnv={t:08x} bytes=153600" for t in ticks
        ]
        + ["EXPLORE_CASE case=0"]
    ]


def fight(hashes="a b c d e", state="1", stage=3):
    return dict(stage=stage, state=state, hashes=hashes.split())


class VerifyFrames(unittest.TestCase):
    def test_reading_pairs_each_case_with_its_ticks(self):
        cases = frames.read_frames("sweep", PLAN, report(), log([1, 2], [1, 2]))
        self.assertEqual(list(cases), NAMES)
        self.assertEqual(cases[NAMES[0]]["hashes"], ["00000001", "00000002"])
        self.assertEqual(cases[NAMES[1]]["stage"], 6)

    def test_reading_rejects_incomplete_runs(self):
        for ticks in ([1], [1, 1, 2], [2, 1], [1, 2, 3]):
            with self.assertRaisesRegex(ValueError, "Castle Rooftop.*every tick"):
                frames.read_frames("sweep", PLAN, report(), log([1, 2], ticks))
        with self.assertRaisesRegex(ValueError, "missing"):
            frames.read_frames("sweep", PLAN, report(), log([1, 2]))
        with self.assertRaisesRegex(ValueError, "every tick"):
            frames.read_frames("sweep", PLAN, report(failed="1"), log([1, 2], [1, 2]))

    def test_matching_frames_pass(self):
        self.assertEqual(frames.compare(dict(x=fight()), dict(x=fight())), [])

    def test_a_difference_names_the_fight_and_frames(self):
        (one,) = frames.compare(
            {NAMES[0]: fight(), "y": fight()}, {NAMES[0]: fight("a X X d X"), "y": fight()}
        )
        self.assertEqual(one["ticks"], [2, 3, 5])
        self.assertEqual(one["message"], NAMES[0] + ": 3 of 5 frames differ, at ticks 2-3, 5")

    def test_gameplay_length_and_missing_fights_differ(self):
        (one,) = frames.compare(dict(x=fight()), dict(x=fight(state="2")))
        self.assertIn("gameplay differs", one["message"])
        for before, after in (("a b c", "a b c d e"), ("a b c d e", "a b c")):
            (one,) = frames.compare(dict(x=fight(before)), dict(x=fight(after)))
            self.assertEqual(one["ticks"], [4, 5])
        self.assertIn("only in the baseline", frames.compare(dict(x=fight()), {})[0]["message"])
        self.assertIn("only in the current run", frames.compare({}, dict(x=fight()))[0]["message"])

    def test_recorded_form_round_trips(self):
        cases = dict(x=fight(), y=fight("f g"))
        self.assertEqual(frames.unpack(frames.pack(cases)), cases)

    def test_dumps_cover_every_fight_first(self):
        differences = [dict(case=str(n), ticks=list(range(n, n + 5))) for n in range(5)] + [
            dict(case="gone", ticks=[])
        ]
        picks = frames.choose_dumps(differences)
        self.assertEqual(picks[:6], [("0", 0), ("1", 1), ("2", 2), ("3", 3), ("4", 4), ("0", 2)])
        self.assertEqual(len(picks), frames.MAX_DUMPS)
        self.assertEqual(frames.choose_dumps([dict(case="x", ticks=[7])]), [("x", 7)])

    def test_dumped_rows_and_png(self):
        rows = [f"KI_FRAME_ROW case=1 tick=9 y={y} pixels=" + "f801" * 320 for y in range(240)]
        picture = frames.read_dumps(rows)[1, 9]
        with self.assertRaisesRegex(ValueError, "incomplete"):
            frames.read_dumps(rows[:-1])
        image = frames.png(picture)
        self.assertEqual(struct.unpack(">II", image[16:24]), (320, 240))
        start = image.index(b"IDAT")
        length = struct.unpack(">I", image[start - 4 : start])[0]
        raw = zlib.decompress(image[start + 4 : start + 4 + length])
        self.assertEqual((len(raw), raw[:4]), (240 * 961, b"\0\xff\0\0"))

    def test_baseline_covers_every_arena(self):
        baseline = json.loads(frames.BASELINE.read_text())
        cases = frames.unpack(baseline["cases"])
        self.assertTrue(baseline["reason"].strip())
        self.assertEqual(frames.arenas_missing(cases), [])
        self.assertEqual(baseline["summary"], frames.summary(cases))
        del cases[next(name for name in cases if name.startswith("Boxing Gym"))]
        self.assertEqual(frames.arenas_missing(cases), ["Boxing Gym"])


if __name__ == "__main__":
    unittest.main()
