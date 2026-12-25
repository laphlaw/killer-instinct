"""Mock SC64 lifecycle checks; never opens or invokes any device."""

import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from hardware import run_audio_combo_hardware as runner


class FakeProcess:
    pid = 123
    returncode = None

    def __init__(self, events):
        self.events = events

    def poll(self):
        return self.returncode

    def send_signal(self, signal):
        self.events.append("debug-stop")
        self.returncode = 0

    def wait(self, timeout):
        self.events.append("debug-closed")
        return self.returncode


class HardwareRunnerTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.prepared = self.root / "prepared"
        self.prepared.mkdir()
        self.rom = self.prepared / "ki-perf.z64"
        self.rom.write_bytes(b"qualified mock ROM")
        (self.prepared / "main.c").write_text("/* mock main */\n")
        self.pin = self.root / "pinned.o"
        self.pin.write_bytes(b"pinned original object")
        self.meta = {
            "ROM": runner.ident(self.rom),
            "source": runner.ident(self.prepared / "main.c"),
            "pins": {str(self.pin): runner.ident(self.pin)},
        }
        (self.prepared / "build.json").write_text(json.dumps(self.meta))
        self.gate = self.root / "ares.json"
        self.gate.write_text(
            json.dumps(
                {"passed": True, "Ares_only": True, "sha256": runner.ident(self.rom)["sha256"]}
            )
        )
        self.deployer = self.root / "mock-deployer"
        self.deployer.touch()
        self.args = runner.parser().parse_args(
            [
                "--prepared",
                str(self.prepared),
                "--ares-acceptance",
                str(self.gate),
                "--output",
                str(self.root / "out"),
                "--deployer",
                str(self.deployer),
                "--port",
                "serial:///mock/USB",
                "--aux-port",
                "/mock/USB",
            ]
        )
        self.events = []
        self.uploads = []
        self.capture = "[Debug]: Started\nCB_COMPLETE tick=600\n"

    def exchange(self, port, message, timeout):
        self.events.append(message)
        return {"acknowledged": True}

    def mock_run(self, command, **kwargs):
        self.events.append("upload")
        self.uploads.append(command)

    def popen(self, command, **kwargs):
        self.events.append("debug-start")
        self.assertEqual(command[-2:], ["debug", "--no-writeback"])
        self.assertEqual(kwargs["stdin"], runner.subprocess.PIPE)
        kwargs["stdout"].write(self.capture)
        kwargs["stdout"].flush()
        return FakeProcess(self.events)

    def combo(self, prepared, log, reference):
        self.events.append("validate")
        self.assertEqual(log.read_text(), "CB_COMPLETE tick=600\n")
        self.assertEqual(reference, self.gate.resolve())
        return {
            "passed": True,
            "Ares_only": True,
            "ROM": runner.ident(self.rom),
            "summary": [{"window": "mock", "rendered_FPS": 60}],
            "limits": "Inherited Ares-only analyzer text",
        }

    def execute(self, exchange=None, popen=None):
        return runner.execute(
            self.args,
            exchange or self.exchange,
            self.mock_run,
            popen or self.popen,
            self.combo,
            sleep_fn=lambda n: None,
        )

    def receipt(self):
        return json.loads((self.args.output / "acceptance.json").read_text())

    def test_direct_hardware_requires_hash_before_device_access(self):
        self.args.ares_acceptance = None
        self.args.direct_hardware_reason = "User requested hardware-only comparison"
        with self.assertRaises(AssertionError):
            self.execute()
        self.args.expected_sha256 = "incorrect"
        with self.assertRaises(AssertionError):
            self.execute()
        self.assertEqual(self.events, [])

    def test_direct_hardware_receipt_does_not_claim_ares(self):
        self.args.ares_acceptance = None
        self.args.direct_hardware_reason = "User requested hardware-only comparison"
        self.args.expected_sha256 = runner.ident(self.rom)["sha256"]

        def validate(prepared, log, reference):
            self.assertIsNone(reference)
            return {
                "passed": True,
                "Ares_only": True,
                "ROM": runner.ident(self.rom),
                "summary": [],
                "limits": "analyzer",
            }

        result = runner.execute(
            self.args, self.exchange, self.mock_run, self.popen, validate, sleep_fn=lambda n: None
        )
        self.assertTrue(result["passed"])
        self.assertIsNone(result["Ares_gate"])
        self.assertFalse(result["Ares_only"])
        self.assertIn("Ares skipped", result["limits"])
        self.assertEqual(len(self.uploads), 1)

    def test_failed_ping_or_halt_never_writes(self):
        for failure in ("ping", "halt"):
            self.args.output = self.root / ("failed-" + failure)
            with self.assertRaises(AssertionError):
                self.execute(lambda port, message, timeout: {"acknowledged": message != failure})
            self.assertFalse(self.receipt()["write_attempted"])
            self.assertFalse(self.receipt()["passed"])
        self.assertEqual(self.uploads, [])

    def test_single_upload_debug_before_fresh_ping(self):
        result = self.execute()
        self.assertEqual(
            self.events,
            [
                "ping",
                "halt",
                "upload",
                "debug-start",
                "debug-stop",
                "debug-closed",
                "ping",
                "validate",
            ],
        )
        self.assertEqual(len(self.uploads), 1)
        self.assertTrue(result["passed"])
        self.assertTrue(result["physical_hardware"])
        self.assertFalse(result["Ares_only"])
        self.assertFalse(result["performance_credit"])
        self.assertNotIn("rendered_FPS", result["summary"][0])
        self.assertTrue(self.receipt()["boot_acknowledged"])

    def test_native_failure_stops_debug_and_preserves_written_receipt(self):
        self.capture = "ASSERTION FAILED: mock\n"
        with self.assertRaises(AssertionError):
            self.execute()
        receipt = self.receipt()
        self.assertTrue(receipt["rom_written"])
        self.assertFalse(receipt["passed"])
        self.assertTrue((self.args.output / "console.log").exists())
        self.assertEqual(
            self.events, ["ping", "halt", "upload", "debug-start", "debug-stop", "debug-closed"]
        )

    def test_debug_launch_failure_preserves_written_status(self):
        def fail(*args, **kwargs):
            raise OSError("mock launch failure")

        with self.assertRaises(OSError):
            self.execute(popen=fail)
        self.assertTrue(self.receipt()["rom_written"])
        self.assertFalse(self.receipt()["debug_started"])
        self.assertEqual(len(self.uploads), 1)

    def test_bad_pin_rejects_before_preflight(self):
        self.pin.write_bytes(b"changed")
        with self.assertRaises(AssertionError):
            self.execute()
        self.assertEqual(self.events, [])
        self.assertEqual(self.uploads, [])

    def test_post_capture_ping_failure_does_not_reupload(self):
        replies = iter([True, True, False])
        with self.assertRaises(AssertionError):
            self.execute(lambda *args: {"acknowledged": next(replies)})
        self.assertTrue(self.receipt()["rom_written"])
        self.assertFalse(self.receipt()["boot_acknowledged"])
        self.assertEqual(len(self.uploads), 1)

    def test_deadline_stops_debug_without_retry(self):
        self.capture = "game still running\n"
        clock = iter([0, 121])
        with self.assertRaises(TimeoutError):
            runner.execute(
                self.args,
                self.exchange,
                self.mock_run,
                self.popen,
                self.combo,
                clock_fn=lambda: next(clock),
                sleep_fn=lambda n: None,
            )
        self.assertEqual(len(self.uploads), 1)
        self.assertFalse(self.receipt()["passed"])
        self.assertIn("debug-closed", self.events)

    def test_bounded_terminal_schema_and_order(self):
        schema = "CB_LOG_BUFFER capacity=3 count=2 fields=31 record_bytes=124 payload_bytes=372 used_bytes=248 metadata_bytes=12 dropped=0 completion_render_omitted=1 terminal_observer=1 audio_stopped=1 DAC_complete_claim=0 first_frame=10 last_frame=11 last_tick=599"
        text = (
            "AUDIO tick=600\nCB_DIAGNOSTIC_STOP tick=600 generated_epoch_end=600 audio_stopped=1 terminal_observer=1 DAC_complete_claim=0\n"
            + schema
            + "\nCB_FRAME frame=10 tick=598\nCB_FRAME frame=11 tick=599\nCB_COMPLETE tick=600\n"
        )
        result = {"frames": [{"frame": "10", "tick": "598"}, {"frame": "11", "tick": "599"}]}
        self.assertTrue(runner.bounded_gate({"bounded_logging": True}, text, result)[0])
        for bad in (
            text.replace("dropped=0", "dropped=1"),
            text.replace("used_bytes=248", "used_bytes=124"),
            "CB_FRAME frame=9 tick=1\n" + text,
            text.replace("DAC_complete_claim=0", "DAC_complete_claim=1"),
        ):
            with self.assertRaises(AssertionError):
                runner.bounded_gate({"bounded_logging": True}, bad, result)


if __name__ == "__main__":
    unittest.main()
