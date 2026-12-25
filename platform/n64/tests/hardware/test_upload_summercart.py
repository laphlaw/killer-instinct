"""Guarded uploader regressions; mocks only, never opens USB."""

import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[2] / "tools"
sys.path.insert(0, str(TOOLS))
from hardware import upload_summercart as uploader


class UploadTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        config_env = patch.dict(
            os.environ,
            {"XDG_CONFIG_HOME": str(self.root), "XDG_STATE_HOME": str(self.root / "state")},
            clear=True,
        )
        config_env.start()
        self.addCleanup(config_env.stop)
        self.rom = self.root / "game.z64"
        self.rom.write_bytes(b"qualified test ROM")
        self.gate = self.root / "ares.json"
        self.gate.write_text(
            json.dumps({"passed": True, "Ares_only": True, "sha256": uploader.digest(self.rom)})
        )
        self.deployer = self.root / "deployer"
        self.deployer.touch()
        self.rom_args = ["--rom", str(self.rom), "--ares-acceptance", str(self.gate)]
        self.a = uploader.parser().parse_args(
            [
                *self.rom_args,
                "--deployer",
                str(self.deployer),
                "--port",
                "serial:///mock/usb",
                "--aux-port",
                "/mock/usb",
                "--output",
                str(self.root / "receipt"),
            ]
        )
        self.calls = []
        self.writes = []

    def exchange(self, port, command, timeout):
        self.calls.append(command)
        return {"acknowledged": True}

    def mock_run(self, *args, **kwargs):
        self.writes.append(args[0])

    def execute(self, exchange=None):
        return uploader.execute(self.a, exchange or self.exchange, self.mock_run)

    def test_dry_run_does_not_touch_device_or_create_output(self):
        self.a = uploader.parser().parse_args(
            [
                *self.rom_args,
                "--dry-run",
                "--output",
                str(self.root / "receipt"),
            ]
        )
        self.assertTrue(self.execute()["files_validated"])
        self.assertEqual(self.calls, [])
        self.assertEqual(self.writes, [])
        self.assertFalse(self.a.output.exists())

    def test_live_upload_needs_a_device(self):
        self.a.port = None
        with self.assertRaisesRegex(ValueError, "SC64_PORT"):
            self.execute()
        self.assertFalse(self.calls)
        self.assertFalse(self.a.output.exists())

    def test_local_connection_and_port_overrides(self):
        config = self.root / "ki-port/local.toml"
        config.parent.mkdir()
        config.write_text(
            f"SC64_DEPLOYER = {json.dumps(str(self.deployer))}\n"
            'SC64_PORT = "serial:///mock/cart"\n'
            'SC64_AUX_PORT = "/mock/aux"\n'
        )
        parser = uploader.parser()
        self.a = parser.parse_args([*self.rom_args, "--output", str(self.root / "receipt")])
        self.assertEqual(self.a.deployer, self.deployer)
        result = self.execute(lambda port, *args: {"acknowledged": port == "/mock/aux"})
        self.assertTrue(result["passed"])
        self.assertEqual(self.writes[0][2], "serial:///mock/cart")

        override = parser.parse_args([*self.rom_args, "--port", "serial:///mock/other"])
        self.assertEqual(uploader.resolve_aux_port(override.port, override.aux_port), "/mock/other")
        with patch.dict(os.environ, {"SC64_PORT": "serial:///mock/env"}):
            override = uploader.parser().parse_args(self.rom_args)
            self.assertEqual(override.port, "serial:///mock/env")
            self.assertEqual(uploader.resolve_aux_port(override.port), "/mock/env")

    def test_bad_receipt_and_changed_rom_reject_before_device(self):
        for gate in (
            {"passed": False, "Ares_only": True},
            {"passed": True},
            {"passed": True, "Ares_only": True, "sha256": "wrong"},
        ):
            self.gate.write_text(json.dumps(gate))
            with self.assertRaises(ValueError):
                self.execute()
        self.assertEqual(self.calls, [])

    def test_bridge_completion_is_not_ack(self):
        with self.assertRaises(RuntimeError):
            self.execute(lambda *args: {"SC64_command_accepted": True, "acknowledged": False})
        self.assertEqual(self.writes, [])

    def test_halt_failure_prevents_write(self):
        def exchange(port, command, timeout):
            return {"acknowledged": command == "ping"}

        with self.assertRaises(RuntimeError):
            self.execute(exchange)
        self.assertEqual(self.writes, [])

    def test_success_retries_boot_ping_without_reupload(self):
        replies = iter([True, True, False, True])
        result = self.execute(lambda *args: {"acknowledged": next(replies)})
        self.assertTrue(result["passed"])
        self.assertEqual(len(result["boot_pings"]), 2)
        self.assertEqual(len(self.writes), 1)

    def test_boot_failure_preserves_written_status(self):
        replies = iter([True, True, False, False, False])
        with self.assertRaises(RuntimeError):
            self.execute(lambda *args: {"acknowledged": next(replies)})
        receipt = json.loads((self.a.output / "acceptance.json").read_text())
        self.assertTrue(receipt["rom_written"])
        self.assertFalse(receipt["boot_acknowledged"])
        self.assertEqual(len(self.writes), 1)

    def test_file_changed_during_handoff_prevents_write(self):
        def exchange(port, command, timeout):
            if command == "halt":
                self.rom.write_bytes(b"changed")
            return {"acknowledged": True}

        with self.assertRaises(RuntimeError):
            self.execute(exchange)
        self.assertEqual(self.writes, [])


if __name__ == "__main__":
    unittest.main()
