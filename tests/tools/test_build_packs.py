#!/usr/bin/env python3
"""Check how tools/assets/build_packs.py finds recordings and makes packs.

The real recordings are not available here, so the tests use small stand-in
WAV files. Only the voice matching tests need real FFmpeg.
"""

import hashlib
import io
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import wave
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/assets"))
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/presentation"))

import build_packs  # noqa: E402
from content import pack_installed  # noqa: E402


def wav(samples):
    stream = io.BytesIO()
    with wave.open(stream, "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(31250)
        out.writeframes(samples)
    return stream.getvalue()


def sha(data):
    return hashlib.sha256(data).hexdigest()


def sha256_path(path):
    return sha(path.read_bytes())


ONE = wav(b"\x01\x00" * 10)
TWO = wav(b"\x02\x00" * 12)


def entry(name, data, file):
    return {
        "file": file,
        "bytes": len(data),
        "sha256": sha(data),
        "pcm_sha256": sha(build_packs.wav_samples(data)),
        "frames": len(build_packs.wav_samples(data)) // 2,
        "source": {"name": name, "product": "test", "bytes": len(data), "sha256": sha(data)},
    }


def copy_instead_of_ffmpeg(command, **_):
    """Stand in for FFmpeg: the 'conversion' copies the input."""
    shutil.copyfile(command[command.index("-i") + 1], command[-1])


class BuildPacksTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.content = self.root / "content"
        self.pack = self.content / "packs/voices/test"
        self.pack.mkdir(parents=True)
        manifest = {
            "schema_version": 1,
            "pack": "voices/test",
            "fallback": "the original plays",
            "conversion": [],
            "products": {"test": "test product"},
            "files": [
                entry("ANN_One.wav", ONE, "audio/one.wav"),
                entry("ANN_Two.wav", TWO, "audio/two.wav"),
                entry("ANN_Two.wav", TWO, "audio/two-again.wav"),
            ],
        }
        (self.pack / "sources.json").write_text(json.dumps(manifest))
        self.sources = self.root / "sources"
        self.sources.mkdir()
        for patch in (
            mock.patch.object(build_packs.subprocess, "run", copy_instead_of_ffmpeg),
            mock.patch.object(build_packs.shutil, "which", lambda name: name),
        ):
            patch.start()
            self.addCleanup(patch.stop)

    def tearDown(self):
        self.tmp.cleanup()

    def build(self):
        (result,) = build_packs.build([self.sources], self.content)
        return result

    def test_finds_files_by_contents_in_folders_and_zips(self):
        (self.sources / "renamed").mkdir()
        (self.sources / "renamed/whatever.bin").write_bytes(ONE)
        with zipfile.ZipFile(self.sources / "voices.zip", "w") as archive:
            archive.writestr("deep/folder/other-name.wav", TWO)
        result = self.build()
        self.assertEqual(result.status, "made")
        self.assertEqual((self.pack / "audio/one.wav").read_bytes(), ONE)
        self.assertEqual((self.pack / "audio/two.wav").read_bytes(), TWO)
        self.assertEqual((self.pack / "audio/two-again.wav").read_bytes(), TWO)
        self.assertEqual([p.name for p in self.pack.iterdir() if p.name.startswith(".")], [])
        self.assertEqual(self.build().status, "present")

    def test_copies_go_where_other_builds_read_them(self):
        manifest = json.loads((self.pack / "sources.json").read_text())
        manifest["copies"] = [{"file": "audio/two.wav", "to": "assets/generated/audio/two.wav"}]
        (self.pack / "sources.json").write_text(json.dumps(manifest))
        (self.sources / "one.wav").write_bytes(ONE)
        (self.sources / "two.wav").write_bytes(TWO)
        self.build()
        self.assertEqual((self.root / "assets/generated/audio/two.wav").read_bytes(), TWO)
        (self.root / "assets/generated/audio/two.wav").unlink()
        self.assertEqual(self.build().status, "present")
        self.assertEqual((self.root / "assets/generated/audio/two.wav").read_bytes(), TWO)

    def test_missing_file_makes_nothing_and_is_named(self):
        (self.sources / "one.wav").write_bytes(ONE)
        result = self.build()
        self.assertEqual(result.status, "missing")
        self.assertEqual(result.total, 2)
        self.assertEqual([s["name"] for s in result.missing], ["ANN_Two.wav"])
        self.assertFalse((self.pack / "audio").exists())
        out = io.StringIO()
        build_packs.report([result], "sources/", out)
        self.assertIn("found 1 of 2 files in sources/", out.getvalue())
        self.assertIn("the original plays", out.getvalue())
        self.assertIn("ANN_Two.wav", out.getvalue())

    def test_a_partial_pack_is_made_from_what_is_found(self):
        manifest = json.loads((self.pack / "sources.json").read_text())
        manifest["partial"] = True
        manifest["copies"] = [{"file": "audio/two.wav", "to": "assets/generated/audio/two.wav"}]
        (self.pack / "sources.json").write_text(json.dumps(manifest))
        (self.sources / "one.wav").write_bytes(ONE)
        result = self.build()
        self.assertEqual(result.status, "partial")
        self.assertEqual([s["name"] for s in result.missing], ["ANN_Two.wav"])
        self.assertEqual((self.pack / "audio/one.wav").read_bytes(), ONE)
        self.assertFalse((self.pack / "audio/two.wav").exists())
        self.assertFalse((self.root / "assets/generated/audio/two.wav").exists())
        out = io.StringIO()
        build_packs.report([result], "sources/", out)
        self.assertIn("found 1 of 2 files in sources/; made without the rest", out.getvalue())
        self.assertIn("the original plays", out.getvalue())
        self.assertIn("ANN_Two.wav", out.getvalue())
        # The recording found later completes the pack.
        self.assertEqual(self.build().status, "partial")
        (self.sources / "one.wav").unlink()
        (self.sources / "two.wav").write_bytes(TWO)
        result = self.build()
        self.assertEqual(result.status, "made")
        self.assertEqual(result.missing, [])
        self.assertEqual(self.build().status, "present")
        self.assertEqual((self.root / "assets/generated/audio/two.wav").read_bytes(), TWO)

    def test_a_partial_pack_with_nothing_found_is_missing(self):
        manifest = json.loads((self.pack / "sources.json").read_text())
        manifest["partial"] = True
        (self.pack / "sources.json").write_text(json.dumps(manifest))
        self.assertEqual(self.build().status, "missing")
        self.assertFalse((self.pack / "audio").exists())

    def test_the_matcher_gets_a_fingerprints_file(self):
        (self.sources / "rip.flac").write_bytes(b"x")
        tables = []

        def matcher(command, **_):
            tables.append(json.loads(Path(command[3]).read_text()))
            return mock.Mock(returncode=0, stdout="{}", stderr="")

        with mock.patch.object(build_packs.subprocess, "run", matcher):
            build_packs.find_by_sound([self.sources], {"d": {"rate": 1}}, self.root)
        self.assertEqual(tables, [{"schema_version": 1, "tracks": {"d": {"rate": 1}}}])

    def test_missing_folder_counts_as_empty(self):
        shutil.rmtree(self.sources)
        self.assertEqual(self.build().status, "missing")

    def test_wrong_samples_are_refused(self):
        (self.sources / "one.wav").write_bytes(ONE)
        (self.sources / "two.wav").write_bytes(TWO)

        def wrong(command, **_):
            Path(command[-1]).write_bytes(wav(b"\x09\x00" * 10))

        with mock.patch.object(build_packs.subprocess, "run", wrong):
            with self.assertRaises(build_packs.PackError):
                self.build()
        self.assertFalse((self.pack / "audio").exists())

    def test_same_samples_with_another_header_is_noted(self):
        (self.sources / "one.wav").write_bytes(ONE)
        (self.sources / "two.wav").write_bytes(TWO)

        def other_header(command, **_):
            data = Path(command[command.index("-i") + 1]).read_bytes()
            samples = build_packs.wav_samples(data)
            header = data[: len(data) - len(samples)]
            Path(command[-1]).write_bytes(header + samples + b"\0\0")

        with mock.patch.object(build_packs.subprocess, "run", other_header):
            result = self.build()
        self.assertEqual(result.status, "made")
        self.assertEqual(len(result.notes), 3)

    def test_trim_cuts_part_of_a_recording(self):
        manifest = json.loads((self.pack / "sources.json").read_text())
        manifest["files"][0]["trim"] = {"start_sample": 3, "end_sample": None}
        manifest["files"][1]["trim"] = {"start_sample": 0, "end_sample": 5}
        (self.pack / "sources.json").write_text(json.dumps(manifest))
        (self.sources / "one.wav").write_bytes(ONE)
        (self.sources / "two.wav").write_bytes(TWO)
        commands = []

        def record(command, **_):
            commands.append(command)
            copy_instead_of_ffmpeg(command)

        with mock.patch.object(build_packs.subprocess, "run", record):
            self.build()
        filters = [c[c.index("-af") + 1] if "-af" in c else None for c in commands]
        self.assertEqual(
            filters,
            [
                "atrim=start_sample=3,asetpts=N/SR/TB",
                "atrim=start_sample=0:end_sample=5,asetpts=N/SR/TB",
                None,
            ],
        )
        for trim in (
            {"start_sample": 5, "end_sample": 5},
            {"start_sample": -1, "end_sample": None},
            {"start_sample": 0},
            {"start_sample": 0, "end_sample": 4, "x": 1},
        ):
            with self.subTest(trim=trim):
                with self.assertRaises(build_packs.PackError):
                    build_packs.trim_filter({"file": "audio/x.wav", "trim": trim})

    def sound_setup(self, offset, level=-14.0, frames=None):
        """Make ONE's entry a fingerprinted part of a track found by sound."""
        manifest = json.loads((self.pack / "sources.json").read_text())
        manifest["files"][0]["trim"] = {"start_sample": 4410, "end_sample": 8820}
        manifest["files"][0]["lufs"] = -14.0
        if frames is not None:
            manifest["files"][0]["frames"] = frames
        (self.pack / "sources.json").write_text(json.dumps(manifest))
        (self.sources / "two.wav").write_bytes(TWO)
        source = build_packs.Source(
            "rip.flac", self.sources / "rip.flac", offset=offset, rate=44100, lufs=-10.0
        )
        commands = []

        def record(command, **_):
            commands.append(command)
            copy_instead_of_ffmpeg(command)

        for patch in (
            mock.patch.object(build_packs, "find_by_sound", lambda *_: {sha(ONE): source}),
            mock.patch.object(build_packs, "load_fingerprints", lambda _: {sha(ONE): {}}),
            mock.patch.object(
                build_packs, "loudness", lambda path: -12.0 if "rip" in str(path) else level
            ),
            mock.patch.object(build_packs, "sample_rate", lambda _: 48000),
            mock.patch.object(build_packs.subprocess, "run", record),
        ):
            patch.start()
            self.addCleanup(patch.stop)
        (self.sources / "rip.flac").write_bytes(wav(b"\x03\x00" * 10))
        return commands

    def test_a_rip_found_by_sound_is_cut_where_the_part_falls_in_it(self):
        commands = self.sound_setup(offset=0.25)
        result = self.build()
        self.assertEqual(result.status, "made")
        (cut,) = [c[c.index("-af") + 1] for c in commands if "-af" in c]
        # 0.1 s and 0.2 s in the reference, 0.25 s later in the rip, at 48 kHz;
        # brought from the rip's -12 LUFS to the reference's -10.
        self.assertEqual(
            cut, "atrim=start_sample=16800:end_sample=21600,asetpts=N/SR/TB,volume=2.00dB"
        )
        self.assertIn("recognized by sound", " ".join(result.notes))
        receipt = json.loads((self.pack / build_packs.RECEIPT).read_text())
        self.assertEqual(receipt, {"audio/one.wav": sha256_path(self.pack / "audio/one.wav")})
        self.assertEqual(self.build().status, "present")

    def test_a_part_of_a_longer_rip_is_cut_and_measured_alone(self):
        commands = self.sound_setup(offset=2.0)
        manifest = json.loads((self.pack / "sources.json").read_text())
        del manifest["files"][0]["trim"]
        (self.pack / "sources.json").write_text(json.dumps(manifest))
        source = build_packs.Source(
            "album.flac",
            self.sources / "rip.flac",
            offset=2.0,
            rate=44100,
            lufs=-10.0,
            seconds=0.5,
        )
        measured = []

        def loudness(path):
            measured.append(Path(path).name)
            return -13.0 if path.name == "part.wav" else -14.0

        with (
            mock.patch.object(build_packs, "find_by_sound", lambda *_: {sha(ONE): source}),
            mock.patch.object(build_packs, "loudness", loudness),
        ):
            result = self.build()
        self.assertEqual(result.status, "made")
        # The part is copied out and measured, then cut and converted.
        part, cut = commands[:2]
        self.assertEqual(part[part.index("-ss") :], ["-ss", "2.0000", "-t", "0.5000", part[-1]])
        # From 2 s in the album to 2.5 s, at 48 kHz, brought from -13 LUFS to -10.
        self.assertEqual(
            cut[cut.index("-af") + 1],
            "atrim=start_sample=96000:end_sample=120000,asetpts=N/SR/TB,volume=3.00dB",
        )
        self.assertEqual(measured[0], "part.wav")

    def test_a_rip_that_starts_late_gets_its_silence_back(self):
        commands = self.sound_setup(offset=-0.15)
        self.build()
        (cut,) = [c[c.index("-af") + 1] for c in commands if "-af" in c]
        self.assertTrue(cut.startswith("atrim=start_sample=0:end_sample=2400,"), cut)
        self.assertIn("adelay=delays=2400S:all=1", cut)

    def test_a_rip_at_the_wrong_loudness_is_refused(self):
        self.sound_setup(offset=0.0, level=-20.0)
        with self.assertRaises(build_packs.PackError):
            self.build()
        self.assertFalse((self.pack / "audio").exists())

    def test_a_part_of_the_wrong_length_is_refused(self):
        self.sound_setup(offset=0.0, frames=10 + build_packs.FRAME_TOLERANCE + 1)
        with self.assertRaises(build_packs.PackError):
            self.build()

    def test_check_only_reports(self):
        (self.sources / "one.wav").write_bytes(ONE)
        (self.sources / "two.wav").write_bytes(TWO)
        (result,) = build_packs.build([self.sources], self.content, check=True)
        self.assertEqual(result.status, "ready")
        self.assertFalse((self.pack / "audio").exists())


@unittest.skipUnless(shutil.which("ffmpeg"), "voice matching needs FFmpeg")
class CartridgeVoiceTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.sources = self.root / "sources"
        self.sources.mkdir()
        self.pack = self.root / "content/packs/voices/ki-enhanced"
        self.pack.mkdir(parents=True)
        shutil.copyfile(
            build_packs.CONTENT / "packs/voices/ki-enhanced/pack.json", self.pack / "pack.json"
        )
        manifest = json.loads(
            (build_packs.CONTENT / "packs/voices/ki-enhanced/sources.json").read_text()
        )
        self.ultra, self.breaker = [self.root / c["to"] for c in manifest["copies"]]
        manifest["files"] = [
            entry("ultra.wav", ONE, manifest["copies"][0]["file"]),
            entry("breaker.wav", TWO, manifest["copies"][1]["file"]),
            entry("desktop.wav", wav(b"\x03\x00" * 8), "audio/desktop.wav"),
        ]
        (self.pack / "sources.json").write_text(json.dumps(manifest))

    def build(self, check=False):
        (result,) = build_packs.build([self.sources], self.root / "content", check)
        self.assertEqual(result.status, "missing")  # Desktop pack still incomplete.
        return result

    def test_exact_ultra_alone(self):
        (self.sources / "arbitrary.bin").write_bytes(ONE)
        self.build()
        self.assertEqual(
            build_packs.wav_samples(self.ultra.read_bytes()), build_packs.wav_samples(ONE)
        )
        self.assertFalse(self.breaker.exists())
        self.assertFalse(pack_installed(self.root / "content", "voices", "ki-enhanced"))

    def test_cartridge_calls_stay_separate_until_desktop_pack_is_complete(self):
        content = self.root / "content"
        (self.sources / "one.wav").write_bytes(ONE)
        (self.sources / "two.wav").write_bytes(TWO)
        (result,) = build_packs.build([self.sources], content, n64_only=True)
        self.assertEqual(result.status, "made")
        self.assertTrue(self.ultra.is_file() and self.breaker.is_file())
        self.assertFalse(pack_installed(content, "voices", "ki-enhanced"))

        (self.sources / "one.wav").unlink()
        (self.sources / "two.wav").unlink()
        self.build()
        self.assertFalse(pack_installed(content, "voices", "ki-enhanced"))
        (self.sources / "desktop.wav").write_bytes(wav(b"\x03\x00" * 8))
        (result,) = build_packs.build([self.sources], content)
        self.assertEqual(result.status, "made")
        self.assertTrue(pack_installed(content, "voices", "ki-enhanced"))
        (result,) = build_packs.build([self.sources], content)
        self.assertEqual(result.status, "present")

    def test_corrupt_zip_members_do_not_hide_valid_calls(self):
        archive = self.sources / "optional.zip"
        with zipfile.ZipFile(archive, "w") as z:
            z.writestr("wrong-crc.bin", b"x" * len(TWO))
            z.writestr("notes.txt", b"unrelated")
            z.writestr("valid.wav", ONE)
        data = archive.read_bytes().replace(b"x" * len(TWO), b"y" * len(TWO))
        archive.write_bytes(data.replace(b"unrelated", b"UNRELATED"))
        with mock.patch.object(sys, "stderr", new_callable=io.StringIO) as warnings:
            self.build()
        self.assertIn("wrong-crc.bin", warnings.getvalue())
        self.assertIn("notes.txt", warnings.getvalue())
        self.assertEqual(
            build_packs.wav_samples(self.ultra.read_bytes()), build_packs.wav_samples(ONE)
        )
        self.assertFalse(self.breaker.exists())

    def test_rewrapped_breaker_in_zip_then_add_ultra(self):
        archive = self.sources / "voices.zip"
        flac = subprocess.run(
            ["ffmpeg", "-v", "error", "-i", "pipe:0", "-f", "flac", "pipe:1"],
            input=TWO,
            capture_output=True,
            check=True,
        )
        with zipfile.ZipFile(archive, "w") as z:
            z.writestr("nested/unrelated.wav", wav(b"\x04\x00" * 10))
            z.writestr("nested/renamed.bin", flac.stdout)
        self.assertIn("can make assets/generated/audio/combo-breaker.wav", self.build(True).notes)
        self.assertFalse(self.breaker.exists())
        self.assertFalse((self.pack / "audio").exists())
        self.build()
        self.assertFalse(self.ultra.exists())
        self.assertEqual(
            build_packs.wav_samples(self.breaker.read_bytes()), build_packs.wav_samples(TWO)
        )
        archive.unlink()
        self.breaker.unlink()
        (self.sources / "another.wav").write_bytes(ONE)
        self.build()
        self.assertTrue(self.ultra.exists())
        self.assertTrue(self.breaker.exists())

    def test_reject_wrong_samples_and_longer_clip(self):
        (self.sources / "ultra.wav").write_bytes(wav(b"\x04\x00" * 10))
        (self.sources / "breaker.wav").write_bytes(wav(b"\x02\x00" * 13))
        self.build()
        self.assertFalse(self.ultra.exists())
        self.assertFalse(self.breaker.exists())


class ManifestTest(unittest.TestCase):
    """The committed manifests name sources only by hash and file name."""

    def test_credits_parts_cover_the_combined_edit(self):
        manifests = build_packs.load_manifests(build_packs.CONTENT)
        tracks = build_packs.load_fingerprints(manifests)
        music = next(m for _, m in manifests if m["pack"] == "music/ki-enhanced")
        entry = next(e for e in music["files"] if e["file"] == "audio/credits.wav")
        source = entry["source"]
        self.assertEqual(source["name"], "credits.mp3")
        self.assertEqual(source["album_tracks"], ["The Extreme", "The Way U Move"])
        edit = tracks[source["sha256"]]
        tail, song = edit["parts"]
        self.assertTrue(tail["within"])
        self.assertEqual(tail["album_offset"], 114)
        self.assertFalse(song.get("within"))
        self.assertAlmostEqual(tail["seconds"] + song["seconds"], edit["seconds"], places=3)

    def test_committed_manifests(self):
        manifests = build_packs.load_manifests(build_packs.CONTENT)
        self.assertEqual(
            sorted(m["pack"] for _, m in manifests),
            ["music/ki-enhanced", "voices/ki-enhanced"],
        )
        for folder, manifest in manifests:
            pack = json.loads((folder / "pack.json").read_text())
            declared = set(build_packs_declared(pack["tracks"]))
            self.assertEqual(declared, {e["file"] for e in manifest["files"]}, manifest["pack"])
            for item in manifest["files"]:
                source = item["source"]
                self.assertNotIn("/", source["name"])
                self.assertIn(source["product"], manifest["products"])
                self.assertRegex(source["sha256"], "^[0-9a-f]{64}$")


def build_packs_declared(value):
    if isinstance(value, dict):
        if isinstance(value.get("file"), str):
            yield value["file"]
        for item in value.values():
            yield from build_packs_declared(item)
    elif isinstance(value, list):
        for item in value:
            yield from build_packs_declared(item)


if __name__ == "__main__":
    unittest.main()
