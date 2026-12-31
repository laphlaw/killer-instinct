"""Exercise first-run SDK setup without network, compilers or game assets."""

import io
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/ki-builder"))
import native_sdk as sdk  # noqa: E402


class SetupTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.cache = self.root / "cache"
        self.bundle = self.root / "cli"
        source = self.bundle / "source"
        pins = source / "tools/ci/n64-sdk.txt"
        pins.parent.mkdir(parents=True)
        pins.write_text("n64brew/libdragon a\nHailToDodongo/tiny3d b\n")
        for name in sdk.PATCHES:
            self.patch = source / "platform/n64/third_party" / name
            self.patch.parent.mkdir(parents=True)
            self.patch.write_text("patch")

    def archive(self, *names):
        path = self.root / "sdk.tar.gz"
        with tarfile.open(path, "w:gz") as tar:
            for name in names:
                info = tarfile.TarInfo("project-abc/" + name)
                info.size = 1
                tar.addfile(info, io.BytesIO(b"x"))
        return path

    def test_archive_identity_and_selection(self):
        archive = self.archive("Makefile", "src/game.c", "examples/unused.c")
        dest = self.root / "libdragon"
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            sdk.unpack(archive, dest, "abc", "wrong")
        self.assertFalse(dest.exists())
        with self.assertRaisesRegex(ValueError, "revision"):
            sdk.unpack(archive, dest, "other", sdk.digest(archive))
        sdk.unpack(archive, dest, "abc", sdk.digest(archive))
        self.assertEqual((dest / "src/game.c").read_bytes(), b"x")
        self.assertFalse((dest / "examples").exists())

    def test_no_escape(self):
        archive = self.archive("src/../../outside")
        with self.assertRaisesRegex(ValueError, "Invalid SDK archive"):
            sdk.unpack(archive, self.root / "libdragon", "abc", sdk.digest(archive))
        self.assertFalse((self.root / "outside").exists())

    def test_host_tools_extracted_only_for_checkout(self):
        archive = self.archive("Makefile", "tools/mkdfs/mkdfs.c", "tools/common/asset.c")
        for host_tools in (True, False):
            dest = self.root / str(host_tools) / "libdragon"
            sdk.unpack(archive, dest, "abc", sdk.digest(archive), host_tools=host_tools)
            self.assertEqual((dest / "tools/mkdfs/mkdfs.c").is_file(), host_tools)
            self.assertTrue((dest / "tools/common/asset.c").is_file())

    def test_unrecognized_library_does_not_replace_original(self):
        lib = self.root / "lib"
        lib.mkdir()
        original = lib / "libdragon.a"
        original.write_bytes(b"original")
        (self.root / "normalized.a").write_bytes(b"unexpected")
        with mock.patch.object(sdk.subprocess, "run"):
            with self.assertRaisesRegex(ValueError, "differs"):
                sdk.normalize(self.root / "dragon", lib, self.root / "bin", self.root)
        self.assertEqual(original.read_bytes(), b"original")

    def test_failed_install_never_published(self):
        with mock.patch.object(sdk, "install", side_effect=ValueError("failed")):
            with self.assertRaisesRegex(ValueError, "failed"):
                sdk.prepare(self.bundle, self.cache, False)
        self.assertEqual(list(self.cache.iterdir()), [])

    def test_reuse_damage_and_patch_invalidation(self):
        def install(bundle, root, work, pins, patches):
            library = root / "sdk/mips64-elf/lib/libdragon.a"
            library.parent.mkdir(parents=True)
            library.write_bytes(self.patch.read_bytes())
            (root / "header").write_text("verified")

        with (
            mock.patch.object(sdk, "install", side_effect=install) as setup,
            mock.patch.object(sdk, "LIBDRAGON", sdk.digest(self.patch)),
        ):
            with self.assertRaisesRegex(ValueError, "No cached"):
                sdk.prepare(self.bundle, self.cache, True)
            cached = sdk.prepare(self.bundle, self.cache, False)
            self.assertEqual(sdk.prepare(self.bundle, self.cache, True), cached)
            self.assertEqual(sdk.prepare(self.bundle, self.cache, False), cached)
            (cached / "header").write_text("changed")
            with self.assertRaisesRegex(ValueError, "Damaged"):
                sdk.prepare(self.bundle, self.cache, False)
            self.patch.write_text("different")
            with self.assertRaisesRegex(ValueError, "No cached"):
                sdk.prepare(self.bundle, self.cache, True)
            setup.assert_called_once()


if __name__ == "__main__":
    unittest.main()
