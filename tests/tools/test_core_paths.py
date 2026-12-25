"""Source discovery must support current builds and retained flat-layout fixtures."""

from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from core_paths import core_files, core_path


class CorePathTests(unittest.TestCase):
    def test_every_core_translation_unit_is_discovered_once(self):
        expected = set((ROOT / "core").rglob("*.c"))
        actual = core_files(ROOT, "*.c")
        self.assertEqual(len(actual), len(set(actual)))
        self.assertEqual(set(actual), expected)

    def test_public_headers_resolve_from_their_previous_basename(self):
        for header in (ROOT / "core").rglob("*.h"):
            if "generated" not in header.parts:
                with self.subTest(header=header):
                    self.assertEqual(core_path(ROOT, header.name), header)

    def test_private_includes_do_not_expand_old_flat_discovery(self):
        self.assertEqual(core_files(ROOT, "*.inc"), [ROOT / "core/game/state_fields.inc"])

    def test_legacy_flat_source_remains_usable(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "core/game.c"
            source.parent.mkdir()
            source.write_text("/* retained prior source */\n")
            self.assertEqual(core_path(root, "game.c"), source)
            self.assertEqual(core_files(root, "*.c"), [source])

    def test_mutant_copy_destination_keeps_the_component(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            relative = core_path(ROOT, "cpu_ai_native.c").relative_to(ROOT / "core")
            self.assertEqual(core_path(root, relative), root / "core/ai/cpu_ai_native.c")
            self.assertEqual(core_path(root, "game.c"), root / "core/game/game.c")


if __name__ == "__main__":
    unittest.main()
