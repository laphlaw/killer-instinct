"""Bounded content-plan checks; generated WAVs are synthetic, not retail audio."""

import copy
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import wave

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.presentation.content import ContentError, music_catalog, resolve_presentation
from tools.build.package_presentation import package


class PresentationContentTests(unittest.TestCase):
    def test_legacy_preset_names_resolve_to_remastered(self):
        canonical = resolve_presentation(self.root, "remastered")
        self.assertEqual(canonical["preset"], "remastered")
        for alias in ("remix", "enhanced"):
            self.assertEqual(resolve_presentation(self.root, alias), canonical)

    def test_only_original_and_remastered_presets_exist(self):
        presets = sorted(path.stem for path in (ROOT / "content/presets").glob("*.json"))
        self.assertEqual(presets, ["original", "remastered"])
        with self.assertRaises(ContentError):
            resolve_presentation(self.root, "ki2")

    def test_stage_set_is_ki1_in_original_and_random_in_remastered(self):
        self.assertEqual(resolve_presentation(self.root)["selections"]["stages"], "ki1")
        self.assertEqual(
            resolve_presentation(self.root, "remastered")["selections"]["stages"], "random"
        )
        path = self.root / "presets/remastered.json"
        data = json.loads(path.read_text())
        data["selections"]["stages"] = "ki2"
        path.write_text(json.dumps(data))
        self.assertEqual(
            resolve_presentation(self.root, "remastered")["selections"]["stages"], "ki2"
        )
        for invalid in ("ki3", "all", ""):
            data["selections"]["stages"] = invalid
            path.write_text(json.dumps(data))
            with self.subTest(stages=invalid), self.assertRaises(ContentError):
                resolve_presentation(self.root, "remastered")

    def test_gameplay_is_original_in_original_and_enhanced_in_remastered(self):
        self.assertEqual(resolve_presentation(self.root)["selections"]["gameplay"], "original")
        self.assertEqual(
            resolve_presentation(self.root, "remastered")["selections"]["gameplay"], "enhanced"
        )
        path = self.root / "presets/remastered.json"
        data = json.loads(path.read_text())
        for invalid in ("on", "remastered", ""):
            data["selections"]["gameplay"] = invalid
            path.write_text(json.dumps(data))
            with self.subTest(gameplay=invalid), self.assertRaises(ContentError):
                resolve_presentation(self.root, "remastered")
        path = self.root / "presets/original.json"
        data = json.loads(path.read_text())
        for other in ("ki2", "random"):
            data["selections"]["stages"] = other
            path.write_text(json.dumps(data))
            with self.subTest(original=other), self.assertRaises(ContentError):
                resolve_presentation(self.root)

    def test_repackaging_removes_old_remix_files(self):
        destination = Path(self.temporary.name) / "reused-package"
        for folder in ("presets", "plans"):
            old = destination / folder / "remix.json"
            old.parent.mkdir(parents=True)
            old.write_text("{}")
        package(self.root, destination)
        self.assertTrue((destination / "plans/remastered.json").is_file())
        for folder in ("presets", "plans"):
            self.assertFalse((destination / folder / "remix.json").exists())

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name) / "content"
        # Never copy the user's potentially large/private local music library.
        self.root.mkdir()
        shutil.copytree(ROOT / "content/presets", self.root / "presets")
        # Empty-remastered fixture stays independent of the user's installed default pack.
        preset = json.loads((self.root / "presets/remastered.json").read_text())
        preset["selections"]["music"] = "original"
        preset["selections"]["voices"] = "original"
        preset["selections"]["graphics"] = "original"
        (self.root / "presets/remastered.json").write_text(json.dumps(preset))
        shutil.copy2(ROOT / "content/music-cues.json", self.root / "music-cues.json")
        for pack_id, sample in (("soundtrack-a", 1000), ("soundtrack-b", -2000)):
            directory = self.root / "packs/music" / pack_id
            (directory / "audio").mkdir(parents=True)
            with wave.open(str(directory / "audio/selection.wav"), "wb") as target:
                target.setparams((2, 2, 44100, 0, "NONE", "not compressed"))
                target.writeframes(struct.pack("<hh", sample, sample) * 4410)
            data = dict(
                schema_version=1,
                id=pack_id,
                kind="music",
                version="1.0.0",
                name=pack_id,
                tracks={
                    "music.selection": {
                        "file": "audio/selection.wav",
                        "gain_db": -3,
                        "loop": {"start_frame": 10, "end_frame": 4400},
                    }
                },
            )
            self.write_pack(pack_id, data)

    def write_pack(self, pack_id, data):
        (self.root / "packs/music" / pack_id / "pack.json").write_text(json.dumps(data))

    def pack(self, pack_id="soundtrack-a"):
        return json.loads((self.root / "packs/music" / pack_id / "pack.json").read_text())

    def resolve(self, music="soundtrack-a"):
        return resolve_presentation(self.root, "remastered", music=music)

    def test_original_and_empty_remastered_keep_original_routes(self):
        original = resolve_presentation(self.root)
        remastered = resolve_presentation(self.root, "remastered")
        self.assertEqual(original["music"], remastered["music"])
        self.assertEqual(len(original["music"]), 71)
        self.assertTrue(
            all(route["provider"] == "original" for route in original["music"].values())
        )
        self.assertEqual(original["playback_integration"], "music-pack-v1")
        with self.assertRaises(ContentError):
            resolve_presentation(self.root, "original", music="soundtrack-a")

    def test_two_soundtracks_share_other_selections_and_original_fallback(self):
        first, second = self.resolve(), self.resolve("soundtrack-b")
        for category in ("sfx", "voices", "graphics", "fmvs", "viewport"):
            self.assertEqual(first["selections"][category], second["selections"][category])
        a, b = first["music"]["music.selection"], second["music"]["music.selection"]
        self.assertEqual(a["provider"], "replacement")
        self.assertNotEqual(a["sha256"], b["sha256"])
        self.assertNotEqual(first["plan_sha256"], second["plan_sha256"])
        self.assertEqual(a["original_command"], 9)
        self.assertEqual((a["sample_rate"], a["channels"], a["frames"]), (44100, 2, 4410))
        self.assertEqual(
            first["music"]["music.stage.glacius.slot0"], dict(provider="original", command=1)
        )
        # Temple and Statue share command30, but remain independent cue identities.
        data = self.pack()
        data["tracks"]["music.stage.temple.slot0"] = copy.deepcopy(
            data["tracks"]["music.selection"]
        )
        self.write_pack("soundtrack-a", data)
        plan = self.resolve()
        self.assertEqual(plan["music"]["music.stage.temple.slot0"]["provider"], "replacement")
        self.assertEqual(plan["music"]["music.stage.statue.slot0"]["provider"], "original")

    def test_a_pack_may_replace_ki2_stage_music_which_has_no_original_route(self):
        self.assertNotIn("music.stage.ki2-3.slot0", self.resolve()["music"])
        data = self.pack()
        data["tracks"]["music.stage.ki2-3.slot0"] = copy.deepcopy(data["tracks"]["music.selection"])
        self.write_pack("soundtrack-a", data)
        route = self.resolve()["music"]["music.stage.ki2-3.slot0"]
        self.assertEqual(route["provider"], "replacement")
        self.assertNotIn("original_command", route)
        for cue in ("music.stage.ki2-2.slot0", "music.stage.ki2-3.slot4"):
            with self.subTest(cue=cue):
                data = self.pack()
                data["tracks"][cue] = copy.deepcopy(data["tracks"]["music.selection"])
                self.write_pack("soundtrack-a", data)
                with self.assertRaises(ContentError):
                    self.resolve()
                del data["tracks"][cue]
                self.write_pack("soundtrack-a", data)

    def test_a_pack_may_replace_the_humiliation_music(self):
        self.assertEqual(
            self.resolve()["music"]["music.humiliation"], dict(provider="original", command=4)
        )
        data = self.pack()
        data["tracks"]["music.humiliation"] = copy.deepcopy(data["tracks"]["music.selection"])
        self.write_pack("soundtrack-a", data)
        route = self.resolve()["music"]["music.humiliation"]
        self.assertEqual(route["provider"], "replacement")
        self.assertEqual(route["original_command"], 4)

    def test_ki2_stage_music_cues_name_the_ki2_stage_pack_stages(self):
        cues = json.loads((ROOT / "content/music-cues.json").read_text())
        stages = json.loads((ROOT / "content/packs/stages/ki2/pack.json").read_text())["stages"]
        self.assertEqual(cues["ki2_stages"], [stage["key"] for stage in stages])

    def test_relocation_reproduces_plan_and_file_changes_invalidate_identity(self):
        original = self.resolve()
        moved = self.root.parent / "relocated"
        shutil.copytree(self.root, moved)
        self.assertEqual(original, resolve_presentation(moved, "remastered", music="soundtrack-a"))
        media = self.root / "packs/music/soundtrack-a/audio/selection.wav"
        data = bytearray(media.read_bytes())
        data[-2] ^= 1
        media.write_bytes(data)
        changed = self.resolve()
        self.assertNotEqual(original["plan_sha256"], changed["plan_sha256"])
        self.assertEqual(
            changed["music"]["music.selection"]["sha256"], hashlib.sha256(data).hexdigest()
        )

    def test_missing_declared_assets_and_missing_packs_fail_instead_of_falling_back(self):
        with self.assertRaises(ContentError):
            self.resolve("missing-pack")
        (self.root / "packs/music/soundtrack-a/audio/selection.wav").unlink()
        with self.assertRaises(ContentError):
            self.resolve()

    def test_packaging_plays_the_original_for_a_pack_with_no_files(self):
        preset = json.loads((self.root / "presets/remastered.json").read_text())
        preset["selections"]["music"] = "soundtrack-a"
        (self.root / "presets/remastered.json").write_text(json.dumps(preset))
        (self.root / "packs/music/soundtrack-a/audio/selection.wav").unlink()
        plan = resolve_presentation(self.root, "remastered", absent_packs=True)
        self.assertEqual(plan["selections"]["music"], "original")
        self.assertEqual(plan["music"]["music.selection"]["provider"], "original")
        destination = Path(self.temporary.name) / "absent-pack"
        package(self.root, destination)
        packaged = json.loads((destination / "plans/remastered.json").read_text())
        self.assertEqual(packaged["selections"]["music"], "original")
        preset = json.loads((destination / "presets/remastered.json").read_text())
        self.assertEqual(preset["selections"], packaged["selections"])

    def test_a_music_cue_whose_file_is_missing_plays_the_original(self):
        data = self.pack()
        data["tracks"]["music.credits"] = {"file": "audio/credits.wav"}
        self.write_pack("soundtrack-a", data)
        for absent_packs in (False, True):
            with self.subTest(absent_packs=absent_packs):
                plan = resolve_presentation(
                    self.root, "remastered", music="soundtrack-a", absent_packs=absent_packs
                )
                self.assertEqual(plan["selections"]["music"], "soundtrack-a")
                self.assertEqual(plan["music"]["music.selection"]["provider"], "replacement")
                self.assertEqual(
                    plan["music"]["music.credits"], dict(provider="original", command=77)
                )

    def test_local_tracks_add_to_a_pack_on_one_machine(self):
        plain = self.resolve()
        local = self.root / "packs/music/soundtrack-a/pack.local.json"
        local.write_text(
            json.dumps(
                dict(
                    schema_version=1,
                    tracks={"music.stage.temple.slot0": {"file": "audio/selection.wav"}},
                )
            )
        )
        plan = self.resolve()
        self.assertEqual(plan["music"]["music.stage.temple.slot0"]["provider"], "replacement")
        self.assertEqual(plan["music"]["music.selection"], plain["music"]["music.selection"])
        self.assertIn("local_sha256", plan["music_pack"])
        self.assertNotIn("local_sha256", plain["music_pack"])
        self.assertNotEqual(plan["plan_sha256"], plain["plan_sha256"])
        for tracks in (
            {"music.unknown": {"file": "audio/selection.wav"}},
            {"music.selection": {"file": "audio/missing.wav"}},
            [],
        ):
            with self.subTest(tracks=tracks):
                local.write_text(json.dumps(dict(schema_version=1, tracks=tracks)))
                with self.assertRaises(ContentError):
                    self.resolve()
        local.write_text(json.dumps(dict(schema_version=1, tracks={}, extra=1)))
        with self.assertRaises(ContentError):
            self.resolve()

    def test_local_tracks_play_without_the_packs_own_files(self):
        directory = self.root / "packs/music/soundtrack-a"
        (directory / "audio/selection.wav").rename(directory / "audio/mine.wav")
        plan = resolve_presentation(
            self.root, "remastered", music="soundtrack-a", absent_packs=True
        )
        self.assertEqual(plan["selections"]["music"], "original")
        (directory / "pack.local.json").write_text(
            json.dumps(
                dict(
                    schema_version=1,
                    tracks={"music.stage.temple.slot0": {"file": "audio/mine.wav"}},
                )
            )
        )
        plan = resolve_presentation(
            self.root, "remastered", music="soundtrack-a", absent_packs=True
        )
        self.assertEqual(plan["selections"]["music"], "soundtrack-a")
        self.assertEqual(plan["music"]["music.stage.temple.slot0"]["provider"], "replacement")
        self.assertEqual(plan["music"]["music.selection"]["provider"], "original")
        # With some of the pack's own files installed, they play beside the
        # local tracks, and a cue whose file is missing plays the original.
        (directory / "audio/selection.wav").write_bytes((directory / "audio/mine.wav").read_bytes())
        data = self.pack()
        data["tracks"]["music.credits"] = {"file": "audio/credits.wav"}
        self.write_pack("soundtrack-a", data)
        plan = self.resolve()
        self.assertEqual(plan["music"]["music.selection"]["provider"], "replacement")
        self.assertEqual(plan["music"]["music.stage.temple.slot0"]["provider"], "replacement")
        self.assertEqual(plan["music"]["music.credits"]["provider"], "original")

    def test_invalid_declared_tracks(self):
        original = self.pack()
        invalid_tracks = [
            {"file": "../outside.wav"},
            {"file": "/tmp/outside.wav"},
            {"file": "audio\\selection.wav"},
            {"file": 12},
            {"file": "audio/selection.wav", "gain_db": float("nan")},
            {"file": "audio/selection.wav", "gain_db": True},
            {"file": "audio/selection.wav", "gain_db": 13},
            {"file": "audio/selection.wav", "loop": {"start_frame": 0, "end_frame": 4411}},
            {"file": "audio/selection.wav", "loop": {"start_frame": 10, "end_frame": 10}},
            {"file": "audio/selection.wav", "loop": {"start_frame": False, "end_frame": 100}},
            {"file": "audio/selection.wav", "loop": True},
            {"file": "audio/selection.wav", "damage": 99},
        ]
        for track in invalid_tracks:
            with self.subTest(track=track):
                data = copy.deepcopy(original)
                data["tracks"]["music.selection"] = track
                self.write_pack("soundtrack-a", data)
                with self.assertRaises(ContentError):
                    self.resolve()
        self.write_pack("soundtrack-a", original)
        # A symlink must not turn an otherwise relative path into a cross-pack read.
        file = self.root / "packs/music/soundtrack-a/audio/selection.wav"
        file.unlink()
        file.symlink_to(self.root / "packs/music/soundtrack-b/audio/selection.wav")
        with self.assertRaises(ContentError):
            self.resolve()

    def test_invalid_pack_identity_schema_cue_and_duplicate_keys(self):
        original = self.pack()
        for key, value in (
            ("id", "wrong-id"),
            ("kind", "voices"),
            ("schema_version", True),
            ("schema_version", 2),
            ("version", "latest"),
            ("name", ""),
        ):
            with self.subTest(key=key, value=value):
                data = dict(original, **{key: value})
                self.write_pack("soundtrack-a", data)
                with self.assertRaises(ContentError):
                    self.resolve()
        data = copy.deepcopy(original)
        data["tracks"]["music.typo"] = data["tracks"].pop("music.selection")
        self.write_pack("soundtrack-a", data)
        with self.assertRaises(ContentError):
            self.resolve()
        path = self.root / "packs/music/soundtrack-a/pack.json"
        path.write_text('{"schema_version":1,"schema_version":1}')
        with self.assertRaisesRegex(ContentError, "duplicate JSON key"):
            self.resolve()

    def test_truncated_wrong_width_and_empty_wav_rejected(self):
        path = self.root / "packs/music/soundtrack-a/audio/selection.wav"
        original = path.read_bytes()
        for raw in (original[:-1], b"not a wave"):
            with self.subTest(length=len(raw)):
                path.write_bytes(raw)
                with self.assertRaises(ContentError):
                    self.resolve()
        for width, frames in ((1, 4410), (2, 0)):
            with wave.open(str(path), "wb") as target:
                target.setparams((1, width, 44100, 0, "NONE", "not compressed"))
                target.writeframes(bytes(width * frames))
            with self.assertRaises(ContentError):
                self.resolve()

    def test_presets_reject_unknown_and_unimplemented_choices(self):
        path = self.root / "presets/remastered.json"
        original = path.read_text()
        for category, selection in (
            ("voices", "new-voices"),
            ("sfx", "new-effects"),
            ("graphics", "hd"),
            ("viewport", "wide"),
            ("rules", "easy"),
        ):
            data = json.loads(original)
            data["selections"][category] = selection
            path.write_text(json.dumps(data))
            with self.assertRaises(ContentError):
                self.resolve()

    def test_catalog_matches_existing_stage_bindings_without_command_alias_collapse(self):
        source = (ROOT / "platform/desktop/game/stage.c").read_text()
        rows = re.findall(
            r'\{"/[^"\n]+","[^"\n]+","[^"\n]+","([a-z0-9]+)",\d+,\{([0-9,]+)\}', source
        )
        self.assertEqual(len(rows), 17)
        catalog = music_catalog(self.root)
        expected = {"music.selection": 9, "music.credits": 77, "music.humiliation": 4}
        for stage, quartet in rows:
            expected.update(
                {
                    f"music.stage.{stage}.slot{slot}": int(command)
                    for slot, command in enumerate(quartet.split(","))
                }
            )
        self.assertEqual(catalog, expected)
        self.assertEqual(len(catalog), 71)

    def test_cli_success_and_failure_are_machine_readable(self):
        command = [
            sys.executable,
            str(ROOT / "tools/build/resolve_presentation.py"),
            "--content-root",
            str(self.root),
            "--preset",
            "remastered",
            "--music",
            "soundtrack-a",
        ]
        valid = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(valid.returncode, 0, valid.stderr)
        self.assertEqual(json.loads(valid.stdout), self.resolve())
        invalid = subprocess.run(command[:-1] + ["missing"], capture_output=True, text=True)
        self.assertEqual(invalid.returncode, 2)
        self.assertEqual(invalid.stdout, "")
        self.assertIn("Presentation configuration error", invalid.stderr)

    def test_native_packaging_rejects_unsupported_format_and_copies_valid_selection_track(self):
        preset = self.root / "presets/remastered.json"
        data = json.loads(preset.read_text())
        data["selections"]["music"] = "soundtrack-a"
        preset.write_text(json.dumps(data))
        destination = self.root.parent / "bundle"
        with self.assertRaisesRegex(ValueError, "mono31250"):
            package(self.root, destination)
        self.assertFalse(destination.exists())
        media = self.root / "packs/music/soundtrack-a/audio/selection.wav"
        with wave.open(str(media), "wb") as w:
            w.setparams((1, 2, 31250, 0, "NONE", "not compressed"))
            w.writeframes(struct.pack("<h", 1000) * 4410)
        manifest = self.pack()
        manifest["tracks"]["music.credits"] = copy.deepcopy(manifest["tracks"]["music.selection"])
        manifest["tracks"]["music.stage.ki2-3.slot0"] = copy.deepcopy(
            manifest["tracks"]["music.selection"]
        )
        manifest["tracks"]["music.humiliation"] = copy.deepcopy(
            manifest["tracks"]["music.selection"]
        )
        self.write_pack("soundtrack-a", manifest)
        package(self.root, destination)
        plan = json.loads((destination / "plans/remastered.json").read_text())
        self.assertEqual(plan["music"]["music.credits"]["original_command"], 77)
        self.assertEqual(plan["music"]["music.credits"]["provider"], "replacement")
        self.assertEqual(plan["music"]["music.stage.ki2-3.slot0"]["provider"], "replacement")
        self.assertEqual(plan["music"]["music.humiliation"]["provider"], "replacement")
        self.assertEqual(plan["music"]["music.humiliation"]["original_command"], 4)
        self.assertEqual(
            resolve_presentation(self.root, "original")["music"]["music.credits"],
            dict(provider="original", command=77),
        )
        route = plan["music"]["music.selection"]
        self.assertEqual((destination / route["file"]).read_bytes(), media.read_bytes())
        self.assertEqual(route["sha256"], hashlib.sha256(media.read_bytes()).hexdigest())
        self.assertEqual(plan["selections"]["voices"], "original")

    def test_voice_pack_is_independent_pinned_one_shot_with_original_fallback(self):
        directory = self.root / "packs/voices/announcer"
        directory.mkdir(parents=True)
        media = directory / "breaker.wav"
        with wave.open(str(media), "wb") as w:
            w.setparams((1, 2, 31250, 0, "NONE", "not compressed"))
            w.writeframes(struct.pack("<h", 1234) * 1000)
        manifest = dict(
            schema_version=1,
            id="announcer",
            kind="voices",
            version="1.0.0",
            name="Announcer",
            tracks={"voice.announcer.combo-breaker": dict(file="breaker.wav", gain_db=-6)},
        )
        path = directory / "pack.json"
        path.write_text(json.dumps(manifest))
        preset = self.root / "presets/remastered.json"
        data = json.loads(preset.read_text())
        data["selections"]["voices"] = "announcer"
        preset.write_text(json.dumps(data))
        a, b = self.resolve(), self.resolve("soundtrack-b")
        self.assertEqual(a["voices"], b["voices"])
        self.assertEqual(a["voices"]["voice.announcer.combo-breaker"]["original_command"], 5358)
        self.assertIsNone(a["voices"]["voice.announcer.combo-breaker"]["loop"])
        self.assertEqual(
            resolve_presentation(self.root, "original")["voices"]["voice.announcer.combo-breaker"],
            dict(provider="original", command=5358),
        )
        # Package with original music so this tests the valid voice format alone.
        data["selections"]["music"] = "original"
        preset.write_text(json.dumps(data))
        destination = self.root.parent / "voice-bundle"
        package(self.root, destination)
        route = a["voices"]["voice.announcer.combo-breaker"]
        self.assertEqual((destination / route["file"]).read_bytes(), media.read_bytes())
        # Equal-weight variants retain their own pinned assets and mix gains.
        manifest["tracks"]["voice.announcer.triple"] = {
            "variants": [
                {"file": "breaker.wav", "gain_db": -3},
                {"file": "breaker.wav", "gain_db": -6},
            ]
        }
        path.write_text(json.dumps(manifest))
        variant_plan = self.resolve()
        variants = variant_plan["voices"]["voice.announcer.triple"]["variants"]
        self.assertEqual([v["gain_db"] for v in variants], [-3, -6])
        self.assertTrue(all(v["sha256"] == route["sha256"] for v in variants))
        package(self.root, destination)
        for invalid in (
            [],
            [{"file": "missing.wav"}],
            True,
            [{"file": "breaker.wav", "loop": {"start_frame": 0, "end_frame": 100}}],
        ):
            manifest["tracks"]["voice.announcer.triple"]["variants"] = invalid
            path.write_text(json.dumps(manifest))
            with self.assertRaises(ContentError):
                self.resolve()
        del manifest["tracks"]["voice.announcer.triple"]
        manifest["tracks"]["voice.announcer.combo-breaker"]["loop"] = dict(
            start_frame=0, end_frame=1000
        )
        path.write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ContentError, "one-shot"):
            self.resolve()
        manifest["tracks"]["voice.announcer.combo-breaker"].pop("loop")
        manifest["tracks"]["voice.announcer.typo"] = manifest["tracks"].pop(
            "voice.announcer.combo-breaker"
        )
        path.write_text(json.dumps(manifest))
        with self.assertRaises(ContentError):
            self.resolve()

    def test_combo_graphics_are_independent_pinned_and_validate_pixels(self):
        directory = self.root / "packs/graphics/labels"
        directory.mkdir(parents=True)
        raw = b"KICL" + struct.pack(">HH", 2, 2) + struct.pack(">HB", 0x7FFF, 4) * 4
        (directory / "label.bin").write_bytes(raw)
        manifest = dict(
            schema_version=1,
            id="labels",
            kind="graphics",
            version="1.0.0",
            name="Labels",
            labels={cue: dict(file="label.bin") for cue in ("combo.crazy", "combo.godlike")},
        )
        (directory / "pack.json").write_text(json.dumps(manifest))
        preset = self.root / "presets/remastered.json"
        data = json.loads(preset.read_text())
        data["selections"]["graphics"] = "labels"
        preset.write_text(json.dumps(data))
        a, b = self.resolve(), self.resolve("soundtrack-b")
        self.assertEqual(a["graphics"], b["graphics"])
        self.assertEqual(a["graphics"]["combo.crazy"]["sha256"], hashlib.sha256(raw).hexdigest())
        self.assertEqual(resolve_presentation(self.root, "original")["graphics"], {})
        for invalid in (raw[:-1], raw[:10] + bytes([5]) + raw[11:], b"NOPE" + raw[4:]):
            (directory / "label.bin").write_bytes(invalid)
            with self.assertRaises(ContentError):
                self.resolve()


if __name__ == "__main__":
    unittest.main()
