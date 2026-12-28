#!/usr/bin/env python3
"""Check that tools/assets/audio_match.py recognizes other rips of a track.

The tracks are synthetic: random notes and drum hits, not real music. The test
needs NumPy and FFmpeg; tests/unit/suites.mk runs it with the Python that
tools/assets/setup.py installs, and it is skipped where NumPy is missing.
"""

import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
import wave
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/assets"))

import build_packs  # noqa: E402

try:
    import numpy as np

    import audio_match
except ImportError:
    np = None

RATE = 44100


def track(seed, seconds=40.0):
    """A synthetic piece: a bar of notes and hits every 2 seconds, varied by seed."""
    random = np.random.default_rng(seed)
    out = np.zeros(int(seconds * RATE))
    t = np.arange(int(0.25 * RATE)) / RATE
    for start in np.arange(0, seconds - 0.3, 0.25):
        note = 110 * 2 ** (random.integers(0, 24) / 12)
        tone = np.sin(2 * np.pi * note * t) * np.exp(-6 * t) * random.uniform(0.2, 0.6)
        if random.random() < 0.4:
            tone += random.normal(0, 0.3, len(t)) * np.exp(-30 * t)
        at = int(start * RATE)
        out[at : at + len(t)] += tone
    return out / np.abs(out).max() * 0.8


def write(path, samples, rate=RATE):
    with wave.open(str(path), "wb") as stream:
        stream.setnchannels(1)
        stream.setsampwidth(2)
        stream.setframerate(rate)
        stream.writeframes((samples * 32767).astype("<i2").tobytes())


@unittest.skipUnless(np is not None and shutil.which("ffmpeg"), "needs NumPy and FFmpeg")
class AudioMatchTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.tmp.name)
        cls.music = track(1)
        write(cls.dir / "reference.wav", cls.music)
        cls.reference = audio_match.fingerprint(cls.dir / "reference.wav")

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def encode(self, name, filters, *codec):
        out = self.dir / name
        subprocess.run(
            ["ffmpeg", "-v", "error", "-y", "-i", str(self.dir / "reference.wav")]
            + (["-af", filters] if filters else [])
            + [*codec, str(out)],
            check=True,
        )
        return out

    def test_fingerprint_records_rate_length_and_loudness(self):
        self.assertEqual(self.reference["rate"], RATE)
        self.assertAlmostEqual(self.reference["seconds"], 40.0, places=2)
        self.assertLess(self.reference["lufs"], 0)

    def test_other_rips_match_with_their_shift(self):
        rips = {
            "same.flac": (self.encode("same.flac", None, "-c:a", "flac"), 0.0),
            "later.m4a": (
                self.encode("later.m4a", "adelay=300:all=1,volume=-6dB", "-c:a", "aac"),
                0.3,
            ),
            "earlier-48k.wav": (
                self.encode("earlier-48k.wav", "atrim=start=0.2", "-ar", "48000"),
                -0.2,
            ),
        }
        found = audio_match.locate({"t": self.reference}, [rips["same.flac"][0]])
        self.assertEqual(found["t"]["offset"], 0.0)
        for name, (path, shift) in rips.items():
            with self.subTest(rip=name):
                score, offset = audio_match.compare(audio_match.decode(path), self.reference)
                self.assertGreater(score, audio_match.MIN_SCORE)
                # AAC adds its own priming delay of a few milliseconds.
                self.assertAlmostEqual(offset, shift, delta=0.03 if name.endswith("m4a") else 0.003)

    def test_another_track_does_not_match(self):
        write(self.dir / "other.wav", track(2))
        score, offset = audio_match.compare(
            audio_match.decode(self.dir / "other.wav"), self.reference
        )
        self.assertIsNone(offset)
        self.assertLess(score, audio_match.MIN_SCORE)
        self.assertEqual(audio_match.locate({"t": self.reference}, [self.dir / "other.wav"]), {})

    def test_similar_band_levels_cannot_replace_the_required_onsets(self):
        # Change the beat spacing too. All synthetic tracks share a fixed drum grid.
        write(self.dir / "different.wav", track(7), rate=48000)
        other = audio_match.fingerprint(self.dir / "different.wav")
        reference = dict(self.reference, onsets=other["onsets"], min_onset_score=0.5)
        score, offset = audio_match.compare(
            audio_match.decode(self.dir / "reference.wav"), reference
        )
        self.assertGreater(score, audio_match.MIN_SCORE)
        self.assertIsNone(offset)

    def test_pack_joins_a_tail_and_a_whole_track_in_manifest_order(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sources = root / "sources"
            sources.mkdir()
            pack = root / "content/packs/music/example"
            pack.mkdir(parents=True)
            tail, song = track(8, 12), track(9, 16)
            write(root / "tail.wav", tail)
            write(sources / "a.wav", song)
            write(root / "edit.wav", np.concatenate([tail, song]))
            reference = audio_match.fingerprint(root / "edit.wav")
            reference["parts"] = [
                audio_match.fingerprint(root / "tail.wav", within=True),
                audio_match.fingerprint(sources / "a.wav"),
            ]
            reference["parts"][0]["album_offset"] = 8.0
            for part in reference["parts"]:
                part["min_onset_score"] = 0.5
            table = {"schema_version": 1, "tracks": {"edit": reference}}
            (pack / "fingerprints.json").write_text(json.dumps(table))
            entry = {
                "file": "audio/edit.wav",
                "source": {"sha256": "edit", "bytes": 1},
                "frames": 28 * 31250,
                "lufs": reference["lufs"],
                "sha256": "unused",
            }
            manifest = {
                "schema_version": 1,
                "pack": "music/example",
                "conversion": ["-ac", "1", "-ar", "31250", "-c:a", "pcm_s16le"],
                "fallback": "arcade",
                "files": [entry],
            }
            (pack / "sources.json").write_text(json.dumps(manifest))

            def build(check=False):
                return build_packs.build([sources], root / "content", check)[0]

            output = pack / entry["file"]
            self.assertEqual(build().status, "missing")
            write(root / "album.wav", np.concatenate([track(10, 8), tail]) * 0.5)
            with zipfile.ZipFile(sources / "z.zip", "w") as archive:
                archive.write(root / "album.wav", "nested/renamed.wav")
            self.assertEqual(build(check=True).status, "ready")
            self.assertFalse(output.exists())
            result = build()
            self.assertEqual(result.status, "made")
            self.assertIn("z.zip:nested/renamed.wav + a.wav", result.notes[0])
            with wave.open(str(output)) as stream:
                self.assertEqual(stream.getnframes(), entry["frames"])
            actual = audio_match.decode(output)
            expected = audio_match.decode(root / "edit.wav")
            self.assertGreater(np.corrcoef(actual, expected)[0, 1], 0.99)
            self.assertEqual(build().status, "present")

            # A complete edit matched by sound takes priority even if found last.
            output.unlink()
            shutil.copyfile(root / "edit.wav", sources / "zzz.wav")
            self.assertIn("made from zzz.wav,", build().notes[0])

    def test_a_part_is_found_inside_a_longer_track(self):
        part = track(3, seconds=12.0)
        write(self.dir / "part.wav", part)
        album = np.concatenate([track(4, seconds=10.0), part, track(5, seconds=8.0)])
        write(self.dir / "album.wav", album * 0.5)
        plain = audio_match.fingerprint(self.dir / "part.wav")
        self.assertNotIn("within", plain)
        self.assertEqual(audio_match.locate({"t": plain}, [self.dir / "album.wav"]), {})
        within = audio_match.fingerprint(self.dir / "part.wav", within=True)
        self.assertIs(within["within"], True)
        found = audio_match.locate({"t": within}, [self.dir / "album.wav"])
        self.assertAlmostEqual(found["t"]["offset"], 10.0, delta=0.003)
        # Another longer track does not hold the part.
        write(self.dir / "other-album.wav", track(6, seconds=30.0))
        self.assertEqual(audio_match.locate({"t": within}, [self.dir / "other-album.wav"]), {})

    def locate_command(self, fingerprints, *files):
        return subprocess.run(
            [sys.executable, audio_match.__file__, "locate", str(fingerprints)]
            + [str(path) for path in files],
            capture_output=True,
            text=True,
        )

    def test_locate_command_reads_a_pack_fingerprints_file(self):
        pack = self.dir / "fingerprints.json"
        pack.write_text(json.dumps({"schema_version": 1, "tracks": {"t": self.reference}}))
        rip = self.encode("command.flac", None, "-c:a", "flac")
        result = self.locate_command(pack, rip)
        self.assertEqual(result.returncode, 0, result.stderr)
        found = json.loads(result.stdout)
        self.assertEqual(set(found), {"t"})
        self.assertEqual(found["t"]["path"], str(rip))
        self.assertEqual(found["t"]["offset"], 0.0)

    def test_locate_command_refuses_a_file_that_is_not_a_pack_fingerprints_file(self):
        for name, data in (
            ("bare.json", {"t": self.reference}),
            ("no-tracks.json", {"schema_version": 1}),
            ("schema-2.json", {"schema_version": 2, "tracks": {"t": self.reference}}),
        ):
            with self.subTest(file=name):
                path = self.dir / name
                path.write_text(json.dumps(data))
                result = self.locate_command(path)
                self.assertEqual(result.returncode, 2)
                self.assertIn(name, result.stderr)


if __name__ == "__main__":
    unittest.main()
