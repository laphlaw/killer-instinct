"""Check the isolated bundle paths with synthetic files and no Apple tools."""

from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/ki-builder"))
import mac_bundle  # noqa: E402
import native_build  # noqa: E402


class BundleTest(unittest.TestCase):
    def test_first_run_kit_excludes_sdk_from_both_prefixes(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            base = root / "cli"
            for prefix in ("sdk", "toolchain"):
                for name in ("lib/libdragon.a", "include/libdragon.h"):
                    path = root / prefix / "mips64-elf" / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.touch()
            target = root / "toolchain/mips64-elf"
            (target / "include/dfsinternal.h").touch()
            (target / "lib/libc.a").touch()
            (root / "toolchain/lib/gcc/mips64-elf").mkdir(parents=True)
            with (
                mock.patch.object(
                    mac_bundle.helpers,
                    "sdk_common",
                    return_value=root / "src/libdragon/tools/common",
                ),
                mock.patch.object(mac_bundle, "copy"),
            ):
                mac_bundle.sdk_tools(base, mock.Mock(), bootstrap=True)
            files = [path.name for path in base.rglob("*") if path.is_file()]
            self.assertEqual(files, ["libc.a"])

    def test_audit(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            base = root / "kit"
            base.mkdir()
            (base / "program").write_bytes(bytes.fromhex("cffaedfe"))
            (base / "local").touch()
            (root / "outside").touch()
            with mock.patch.object(mac_bundle, "links") as links:
                links.return_value = ["@loader_path/local", "/usr/lib/libSystem.B.dylib"]
                self.assertEqual(mac_bundle.audit(base), 1)
                for external in ("@loader_path/../outside", "/opt/tools/example.dylib"):
                    links.return_value = [external]
                    with self.assertRaisesRegex(ValueError, "External dependency"):
                        mac_bundle.audit(base)
                links.return_value = []
                (base / "escape").symlink_to(root / "outside")
                with self.assertRaisesRegex(ValueError, "external symlink"):
                    mac_bundle.audit(base)

    def test_reject_external_interpreter(self):
        with mock.patch.object(native_build, "ROOT", Path("kit/source")):
            with self.assertRaisesRegex(ValueError, "own Python"):
                native_build.build(None, Path("kit"))

    def test_separate_same_named_runtime_libraries(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            libs = mac_bundle.Libraries(root / "kit")
            first = root / "python/libzstd.1.dylib"
            second = root / "media/libzstd.1.dylib"
            first.parent.mkdir()
            second.parent.mkdir()
            first.write_bytes(b"first")
            second.write_bytes(b"second")
            with (
                mock.patch.object(sys, "base_prefix", str(first.parent)),
                mock.patch.object(libs, "relocate"),
            ):
                a = libs.library(first)
                b = libs.library(second)
                self.assertNotEqual(a, b)
                self.assertEqual(a.read_bytes(), b"first")
                self.assertEqual(b.read_bytes(), b"second")


if __name__ == "__main__":
    unittest.main()
