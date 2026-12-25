"""Content ownership, stable save identities and transactional stage packaging."""

import hashlib
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.presentation.content import ContentError
from tools.presentation.stages import package_stages, stage_pack


class StagePackTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / "content"
        self.pack = self.root / "packs/stages/ki2"
        self.pack.mkdir(parents=True)
        self.data = json.loads((ROOT / "content/packs/stages/ki2/pack.json").read_text())
        for row in self.data["stages"] + self.data["companions"]:
            payload = ("synthetic:" + row["file"]).encode()
            path = self.pack / row["file"]
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(payload)
            row["sha256"] = hashlib.sha256(payload).hexdigest()
        self.write()

    def write(self):
        (self.pack / "pack.json").write_text(json.dumps(self.data))

    def test_relocated_pack_keeps_runtime_paths_and_catalog_order(self):
        relocated = Path(self.temp.name) / "moved"
        shutil.copytree(self.root, relocated)
        out = Path(self.temp.name) / "app/assets"
        header = Path(self.temp.name) / "generated/catalog.h"
        package_stages(relocated, out, header)
        for row in self.data["stages"] + self.data["companions"]:
            self.assertEqual(
                (out / row["runtime_path"].lstrip("/")).read_bytes(),
                (self.pack / row["file"]).read_bytes(),
            )
        text = header.read_text()
        self.assertLess(text.index("ki2-15"), text.index("ki2-6"))
        self.assertNotIn(str(self.root), text)
        before = header.stat().st_mtime_ns
        package_stages(relocated, catalog=header)
        self.assertEqual(header.stat().st_mtime_ns, before)

    def test_pack_without_payloads_keeps_the_catalog_and_copies_nothing(self):
        installed = Path(self.temp.name) / "installed.h"
        package_stages(self.root, catalog=installed)
        for row in self.data["stages"] + self.data["companions"]:
            (self.pack / row["file"]).unlink()
        out = Path(self.temp.name) / "app/assets"
        header = Path(self.temp.name) / "generated/catalog.h"
        self.assertIsNone(package_stages(self.root, out, header))
        self.assertEqual(header.read_text(), installed.read_text())
        self.assertFalse(out.exists())

    def test_corrupt_or_missing_payload_does_not_write_partial_outputs(self):
        path = self.pack / self.data["companions"][-1]["file"]
        for corruption in ("changed", "missing"):
            with self.subTest(corruption=corruption):
                if corruption == "changed":
                    path.write_bytes(b"changed")
                else:
                    path.unlink()
                output = Path(self.temp.name) / ("output-" + corruption)
                header = output / "catalog.h"
                with self.assertRaises(ContentError):
                    package_stages(self.root, output, header)
                self.assertFalse(output.exists())

    def test_reordered_catalog_and_escaping_asset_paths_reject(self):
        self.data["stages"][0], self.data["stages"][1] = (
            self.data["stages"][1],
            self.data["stages"][0],
        )
        self.write()
        with self.assertRaises(ContentError):
            stage_pack(self.root)
        self.data["stages"][0], self.data["stages"][1] = (
            self.data["stages"][1],
            self.data["stages"][0],
        )
        self.data["stages"][0]["file"] = "../outside.bin"
        self.write()
        with self.assertRaises(ContentError):
            stage_pack(self.root)

    def test_missing_live_fireball_companion_rejects_before_packaging(self):
        self.data["companions"].pop()
        self.write()
        output = Path(self.temp.name) / "incomplete-app"
        with self.assertRaises(ContentError):
            package_stages(self.root, output)
        self.assertFalse(output.exists())


if __name__ == "__main__":
    unittest.main()
