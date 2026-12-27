"""Exercise the desktop build handoff without Docker or arcade data."""

import io
from threading import Event
import zipfile
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/docker"))
import builder  # noqa: E402
import builder_source  # noqa: E402


class DownloadTest(unittest.TestCase):
    def test_download_exact_commit_and_verify_cache(self):
        data = io.BytesIO()
        with zipfile.ZipFile(data, "w") as archive:
            archive.writestr("killer-instinct-abc/version.mk", "KI_VERSION := 1.0.1")
            archive.writestr("killer-instinct-abc/compose.yaml", "test")
        with zipfile.ZipFile(data) as archive:
            release = dict(
                commit="abc",
                version="1.0.1",
                digest=builder_source.digest(archive, "killer-instinct-abc/"),
            )

        def download(commit, stream, cancel):
            self.assertEqual(commit, "abc")
            stream.write(data.getvalue())

        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.object(builder_source, "download", side_effect=download) as fetch,
        ):
            root = Path(tmp)
            for i in range(3):
                if i == 2:
                    (root / "cache/abc.zip").write_bytes(b"damaged")
                source = builder_source.checkout(
                    root, root / str(i), release, lambda *_: None, Event()
                )
                self.assertEqual((source / "compose.yaml").read_text(), "test")
            self.assertEqual(fetch.call_count, 2)
            with self.assertRaisesRegex(ValueError, "do not match"):
                builder_source.extract(
                    root / "cache/abc.zip", dict(release, digest="bad"), root / "bad"
                )
            self.assertFalse((root / "bad").exists())


class BuilderTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        for patch in (
            mock.patch.object(builder, "ROOT", self.root),
            mock.patch.object(builder, "docker_path", return_value="docker"),
        ):
            patch.start()
            self.addCleanup(patch.stop)
        self.events = []
        self.files = [[], [], [], []]
        for i, name in enumerate(["a game.zip", "disk.raw", "clip.wav", "album.zip"]):
            path = self.root / name
            path.write_text(name)
            self.files[i].append(path)

    def job(self, target):
        return builder.Build(target, self.files, lambda *event: self.events.append(event))

    def test_both_targets_and_audio(self):
        for target in builder.TARGETS:
            with self.subTest(target=target):
                job = self.job(target)

                def compose(command, cwd, env, **kwargs):
                    self.assertEqual(command[-1], job.service)
                    self.assertIn("--build", command)
                    self.assertEqual(cwd, self.root)
                    for key, files in [
                        ("KI_BUILDER_ROMS", self.files[:2]),
                        ("KI_BUILDER_SOURCES", self.files[2:]),
                    ]:
                        staged = [p for p in (cwd / env[key]).rglob("*") if p.is_file()]
                        self.assertCountEqual(
                            [p.read_text() for p in staged],
                            [p.name for group in files for p in group],
                        )
                    job.output.parent.mkdir(exist_ok=True)
                    job.output.write_bytes(b"fixture")
                    proc = mock.MagicMock()
                    proc.__enter__.return_value = proc
                    proc.poll.return_value = proc.returncode = 0
                    proc.stdout = io.StringIO(
                        f"  N64 KI (2013) Ultra: found\nReady: output/{job.output.name}\n"
                    )
                    return proc

                with (
                    mock.patch.object(job, "check"),
                    mock.patch.object(builder.subprocess, "Popen", side_effect=compose),
                ):
                    job.run()
                self.assertEqual(self.events[-1], ("ready", str(job.output)))
                self.assertIn(("audio", "N64 KI (2013) Ultra: found"), self.events)
                self.assertFalse(list((self.root / "build").iterdir()))

    def test_old_rom_does_not_count_as_success(self):
        job = self.job(next(iter(builder.TARGETS)))
        job.output.parent.mkdir()
        job.output.write_bytes(b"old")
        with (
            mock.patch.object(job, "check"),
            mock.patch.object(builder.subprocess, "Popen") as popen,
        ):
            proc = popen.return_value.__enter__.return_value
            proc.stdout = io.StringIO("Docker error\n")
            proc.returncode = proc.poll.return_value = 1
            job.run()
        self.assertEqual(self.events[-1][0], "error")
        self.assertEqual(job.output.read_bytes(), b"old")

    def test_missing_docker(self):
        job = self.job(next(iter(builder.TARGETS)))
        job.docker = None
        job.run()
        self.assertEqual(self.events[-1][0], "error")
        self.assertIn("Install Docker", self.events[-1][1])

    def test_cancel_before_build(self):
        job = self.job(next(iter(builder.TARGETS)))
        job.cancel.set()
        with mock.patch.object(job, "check"), mock.patch.object(job, "compose") as compose:
            job.run()
        compose.assert_not_called()
        self.assertEqual(self.events[-1][0], "cancelled")


if __name__ == "__main__":
    unittest.main()
