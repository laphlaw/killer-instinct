"""Console selection, power, lock and runner checks. Never opens USB or Shortcuts."""

import contextlib
import io
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[2] / "tools"
sys.path.insert(0, str(TOOLS))
from hardware import cartridge_lock, console, console_power, update_summercart_startup as startup
from hardware import upload_summercart as uploader
from hardware.cartridge_lock import CartridgeBusy, CartridgeLock
from hardware.console_power import ConsolePower, PowerError
from hardware.sc64_aux import resolve_aux_port
import local_config

ONE = "ftdi://s:0x0403:0x6014:SC64MOCK1"
TWO = "ftdi://s:0x0403:0x6014:SC64MOCK2"
ONE_SERIAL = "serial:///dev/cu.usbserial-SC64MOCK1"
OFF, ON = "Power off", "Compare algorithm"


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name).resolve()
        self.config = self.root / "ki-port"
        self.config.mkdir()
        env = patch.dict(
            os.environ,
            {
                "XDG_CONFIG_HOME": str(self.root),
                "PATH": os.environ["PATH"],
                "XDG_STATE_HOME": str(self.root / "state"),
            },
            clear=True,
        )
        env.start()
        self.addCleanup(env.stop)
        self.one = self.write("local.toml", ONE, "One")
        self.two = self.write("local-n64-2.toml", TWO, "Two")

    def write(self, name, port, label, **extra):
        path = self.config / name
        values = dict(
            SC64_DEPLOYER="/mock/deployer",
            SC64_PORT=port,
            SC64_POWER_OFF_SHORTCUT=f"{label} Off",
            SC64_POWER_ON_SHORTCUT=f"{label} On",
            **extra,
        )
        path.write_text(
            "".join(f"{key} = {json.dumps(value)}\n" for key, value in values.items() if value)
        )
        return path


class SettingsTests(Base):
    def test_each_file_selects_one_console(self):
        self.assertEqual(local_config.settings()["SC64_PORT"], ONE)
        os.environ["KI_LOCAL_CONFIG"] = str(self.two)
        self.assertEqual(local_config.settings()["SC64_POWER_ON_SHORTCUT"], "Two On")
        self.assertEqual(
            [path.name for path, _ in local_config.console_files()],
            ["local-n64-2.toml", "local.toml"],
        )

    def test_port_forms_name_one_cartridge(self):
        for port in (ONE_SERIAL, "/dev/cu.usbserial-SC64MOCK1", "/dev/tty.usbserial-SC64MOCK1"):
            self.assertTrue(local_config.same_cartridge(ONE, port))
        self.assertFalse(local_config.same_cartridge(ONE, TWO))
        self.assertIsNone(local_config.cartridge_serial("serial:///dev/ttyUSB0"))

    def test_mixed_files_are_refused(self):
        self.write("local.toml", ONE, "One", SC64_AUX_PORT="/dev/cu.usbserial-SC64MOCK2")
        with self.assertRaisesRegex(ValueError, "different cartridges"):
            local_config.settings()
        self.one.write_text('SC64_POWER_OFF_SHORTCUT = "x"\nSC64_POWER_ON_SHORTCUT = "x"\n')
        with self.assertRaisesRegex(ValueError, "separate shortcuts"):
            local_config.settings()

    def test_selected_file_refuses_another_consoles_environment(self):
        os.environ["KI_LOCAL_CONFIG"] = str(self.two)
        os.environ["SC64_PORT"] = ONE
        with self.assertRaisesRegex(ValueError, "SC64_PORT in the environment"):
            local_config.settings()
        del os.environ["SC64_PORT"]
        os.environ["SC64_POWER_OFF_SHORTCUT"] = "One Off"
        with self.assertRaisesRegex(ValueError, "SC64_POWER_OFF_SHORTCUT in the environment"):
            local_config.settings()
        # A shell that already exported this console's own settings is fine.
        del os.environ["SC64_POWER_OFF_SHORTCUT"]
        os.environ.update(local_config.settings())
        self.assertEqual(local_config.settings()["SC64_PORT"], TWO)

    def test_port_override_drops_the_other_consoles_settings(self):
        self.write("local.toml", ONE, "One", SC64_AUX_PORT="/mock/aux")
        os.environ["SC64_PORT"] = TWO
        self.assertEqual(
            {key for key in local_config.settings() if key in local_config.CONSOLE_KEYS},
            {"SC64_PORT"},
        )
        os.environ["SC64_PORT"] = ONE_SERIAL
        self.assertEqual(local_config.settings()["SC64_AUX_PORT"], "/mock/aux")
        self.assertEqual(local_config.settings()["SC64_POWER_ON_SHORTCUT"], "One On")

    def test_one_shortcut_cannot_be_overridden_alone(self):
        os.environ["SC64_POWER_OFF_SHORTCUT"] = "Two Off"
        with self.assertRaisesRegex(ValueError, "both power shortcuts"):
            local_config.settings()

    def test_aux_argument_must_match_the_port(self):
        with self.assertRaisesRegex(ValueError, "different cartridges"):
            resolve_aux_port(ONE, "/dev/cu.usbserial-SC64MOCK2")
        self.assertEqual(resolve_aux_port(ONE, "/mock/aux"), "/mock/aux")


class LockTests(Base):
    def child(self, code, **kwargs):
        prefix = (
            f"import sys; sys.path.insert(0, {str(TOOLS)!r})\n"
            "from hardware.cartridge_lock import CartridgeLock, CartridgeBusy\n"
        )
        return subprocess.Popen(
            [sys.executable, "-c", prefix + code],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            **kwargs,
        )

    def holder(self, port=ONE, brief=False):
        process = self.child(
            f'CartridgeLock({port!r}, "other run", brief={brief}).acquire()\n'
            'print("held", flush=True); sys.stdin.read()'
        )
        self.addCleanup(process.communicate)
        self.addCleanup(process.kill)
        self.assertEqual(process.stdout.readline(), "held\n")
        return process

    def test_second_process_is_refused_at_once_until_the_first_crashes(self):
        holder = self.holder(ONE_SERIAL)
        started = time.monotonic()
        with self.assertRaisesRegex(CartridgeBusy, rf"other run \(process {holder.pid}"):
            CartridgeLock(ONE, "test").acquire()
        self.assertLess(time.monotonic() - started, 5)
        with CartridgeLock(TWO, "test"):
            pass
        holder.kill()
        holder.wait()
        with CartridgeLock(ONE, "test"):
            pass

    def test_brief_read_is_waited_for(self):
        holder = self.holder(brief=True)
        with patch.object(cartridge_lock.time, "sleep", lambda _: holder.kill() or holder.wait()):
            with CartridgeLock(ONE, "test") as lock:
                self.assertEqual(lock.previous["purpose"], "other run")
        holder = self.holder(brief=True)
        with patch.object(cartridge_lock, "BRIEF_WAIT", 0), self.assertRaises(CartridgeBusy):
            CartridgeLock(ONE, "test").acquire()

    def test_nested_use_and_children_share_the_lock(self):
        attempt = f'try:\n  CartridgeLock({ONE!r}, "x").acquire(); print("ok")\nexcept CartridgeBusy: print("busy")'
        with CartridgeLock(ONE, "outer") as lock:
            with CartridgeLock(ONE_SERIAL, "inner"):
                pass
            self.assertEqual(lock.read()["purpose"], "outer")
            self.assertEqual(self.child(attempt).communicate()[0], "ok\n")
            stranger = {
                key: value for key, value in os.environ.items() if key != cartridge_lock.TOKENS
            }
            self.assertEqual(self.child(attempt, env=stranger).communicate()[0], "busy\n")
        self.assertNotIn(cartridge_lock.TOKENS, os.environ)
        self.assertEqual(self.child(attempt).communicate()[0], "ok\n")

    def test_child_with_the_descriptor_outlives_its_parent(self):
        parent = self.child(
            "import subprocess\n"
            f'lock = CartridgeLock({ONE!r}, "parent").acquire()\n'
            'p = subprocess.Popen([sys.executable, "-c", "import sys; sys.stdin.read()"], stdin=subprocess.PIPE,'
            " stdout=subprocess.DEVNULL, pass_fds=lock.fds)\n"
            "print(p.pid, flush=True); sys.stdin.read()"
        )
        pid = int(parent.stdout.readline())
        try:
            # Stop the child first, so its closing stdin cannot end it early.
            os.kill(pid, signal.SIGSTOP)
            parent.kill()
            parent.wait()
            with self.assertRaises(CartridgeBusy):
                CartridgeLock(ONE, "test").acquire()
        finally:
            os.kill(pid, signal.SIGKILL)
            parent.communicate()

    def test_stale_token_does_not_grant_access(self):
        holder = self.holder()
        os.environ[cartridge_lock.TOKENS] = "SC64MOCK1=stale"
        with self.assertRaises(CartridgeBusy):
            CartridgeLock(ONE, "test").acquire()
        holder.kill()

    def test_busy_cartridge_stops_upload_and_startup_update_first(self):
        self.holder()
        rom, gate = self.root / "game.z64", self.root / "ares.json"
        rom.write_bytes(b"qualified test ROM")
        gate.write_text(
            json.dumps({"passed": True, "Ares_only": True, "sha256": uploader.digest(rom)})
        )
        deployer = self.root / "deployer"
        deployer.touch()
        common = [
            "--rom",
            str(rom),
            "--ares-acceptance",
            str(gate),
            "--deployer",
            str(deployer),
            "--aux-port",
            "/mock/aux",
            "--output",
            str(self.root / "out"),
        ]

        def forbidden(*args, **kwargs):
            self.fail("Touched the console")

        with self.assertRaises(CartridgeBusy):
            uploader.execute(uploader.parser().parse_args(common), forbidden, forbidden)
        error = io.StringIO()
        with (
            patch.object(startup, "update", forbidden),
            patch.object(sys, "argv", ["update", *common]),
            contextlib.redirect_stderr(error),
        ):
            self.assertEqual(startup.main(), 1)
        self.assertIn("in use by other run", error.getvalue())
        self.assertFalse((self.root / "out").exists())


class FakeHome:
    """Two consoles whose outlets change when a shortcut runs."""

    def __init__(self):
        self.steps = {ONE: ON, TWO: ON}
        self.effects = []  # One per shortcut run: 'ok', 'hang', 'late', 'error' or 'ignored'.
        self.extra = None  # Port that every shortcut also switches.
        self.pending = None
        self.calls = []
        self.slept = []
        self.timeouts = []
        self.on_read = lambda port: None

    def sleep(self, seconds):
        self.slept.append(seconds)
        if self.pending and seconds >= console_power.LATE_SWITCH:
            self.apply(self.pending)
            self.pending = None

    def apply(self, name):
        step = OFF if name.endswith("Off") else ON
        for port in {ONE if name.startswith("One") else TWO, self.extra} - {None}:
            self.steps[port] = step

    def run(self, argv, **kwargs):
        self.timeouts.append(kwargs["timeout"])
        if argv[0] == console_power.SHORTCUTS:
            if argv[1] == "list":
                return SimpleNamespace(returncode=0, stdout="One Off\nOne On\nTwo Off\nTwo On\n")
            self.calls.append(argv[2])
            effect = self.effects.pop(0) if self.effects else "ok"
            if effect == "late":
                self.pending = argv[2]
            if effect in ("late", "hang"):
                raise subprocess.TimeoutExpired(argv, kwargs["timeout"])
            if effect == "ok":
                self.apply(argv[2])
            return SimpleNamespace(returncode=int(effect == "error"), stdout="")
        port = argv[2]
        self.on_read(port)
        step = self.steps[port]
        if step is None:
            return SimpleNamespace(returncode=1, stdout="")
        return SimpleNamespace(
            returncode=0, stdout=f"SummerCart64\n Current CIC step:  {step}\n Other: x\n"
        )


class PowerTests(Base):
    def setUp(self):
        super().setUp()
        self.home = FakeHome()

    def power(self, port=ONE, **kwargs):
        return ConsolePower(
            "/mock/deployer", port, run=self.home.run, sleep=self.home.sleep, **kwargs
        )

    def test_off_and_on_are_confirmed_and_redundant_commands_are_skipped(self):
        power = self.power()
        entry = power.off()
        self.assertEqual(entry["attempts"], [{"status": 0, "state": "off"}])
        self.assertEqual(entry["others"], {"local-n64-2": {"before": "on", "after": "on"}})
        self.assertTrue(power.off()["skipped"])
        power.on()
        self.assertEqual(self.home.calls, ["One Off", "One On"])
        self.assertEqual(self.home.slept, [console_power.SETTLE] * 2)
        self.assertEqual(set(self.home.timeouts), {30, console_power.INFO_TIMEOUT})

    def test_killed_call_waits_for_a_late_switch_instead_of_retrying(self):
        self.home.effects = ["late"]
        entry = self.power().off()
        self.assertEqual(entry["attempts"], [{"status": "timed out", "state": "off"}])
        self.assertEqual(self.home.slept, [7, 20])
        self.assertEqual(len(self.home.calls), 1)

    def test_hang_and_error_are_retried_twice_then_reported(self):
        self.home.effects = ["hang", "error", "ok"]
        self.assertEqual(len(self.power().off()["attempts"]), 3)
        self.home.steps[ONE] = ON
        self.home.effects = ["hang", "ignored", "hang", "ok"]
        self.home.calls.clear()
        with self.assertRaisesRegex(PowerError, "failed 3 times"):
            self.power().off()
        self.assertEqual(len(self.home.calls), 3)

    def test_unreadable_or_unknown_cartridge_confirms_nothing(self):
        for step in (None, "Unavailable", "Load config", "Die (disabled)", ""):
            for wanted in ("off", "on"):
                self.home.steps[ONE] = step
                self.home.effects = ["ignored"] * 3
                with self.assertRaisesRegex(PowerError, "did not confirm"):
                    self.power().set(wanted)

    def test_another_console_switching_stops_the_run(self):
        self.home.extra = TWO
        with self.assertRaisesRegex(PowerError, "another console"):
            self.power().off()
        self.home.steps = {ONE: ON, TWO: ON}
        self.home.effects = ["ignored", "ok"]
        self.home.extra = TWO
        self.home.calls.clear()
        with self.assertRaisesRegex(PowerError, "another console"):
            self.power().off()
        self.assertEqual(len(self.home.calls), 2)

    def test_losing_another_consoles_reading_stops_the_run(self):
        def lose(port):
            if port == TWO and self.home.calls:
                self.home.steps[TWO] = None

        self.home.on_read = lose
        with self.assertRaisesRegex(PowerError, "nothing usable"):
            self.power().off()

    def test_console_in_use_is_not_read(self):
        holder = LockTests.holder(self, TWO)
        self.home.steps[TWO] = None
        self.home.on_read = lambda port: self.assertEqual(port, ONE)
        self.assertEqual(self.power().off()["others"]["local-n64-2"]["before"], "used")
        holder.kill()

    child = LockTests.child

    def test_console_used_between_reads_is_not_compared(self):
        def use(argv, **kwargs):
            result = self.home.run(argv, **kwargs)
            if argv[0] == console_power.SHORTCUTS:
                with CartridgeLock(TWO, "another run"):
                    self.home.steps[TWO] = OFF
            return result

        entry = ConsolePower("/mock/deployer", ONE, run=use, sleep=self.home.sleep).off()
        self.assertEqual(entry["others"]["local-n64-2"], {"before": "on", "after": "used"})

    def test_busy_console_is_never_switched(self):
        LockTests.holder(self)
        with self.assertRaises(CartridgeBusy):
            self.power().off()
        self.assertEqual(self.home.calls, [])

    def test_shortcuts_must_belong_to_the_cartridge(self):
        with self.assertRaisesRegex(ValueError, "different cartridge"):
            self.power(TWO)
        with self.assertRaisesRegex(ValueError, "different power shortcuts"):
            self.power(TWO, off="One Off", on="One On")
        with self.assertRaisesRegex(ValueError, "different power shortcuts"):
            self.power(ONE, off="Three Off", on="Three On")
        with self.assertRaisesRegex(ValueError, "both power shortcuts"):
            self.power(ONE, off="One Off")
        self.write("local-n64-2.toml", TWO, "One")
        with self.assertRaisesRegex(ValueError, "same power shortcuts"):
            self.power()

    def test_missing_shortcut_is_found_before_switching(self):
        self.power().check_shortcuts()
        self.write("local.toml", ONE, "Three")
        with self.assertRaisesRegex(ValueError, "Missing Home shortcut"):
            self.power().check_shortcuts()


class StartupTests(Base):
    """The updater must not touch the SD card until the cartridge confirms Off."""

    def update(self, home, sd_fails=False):
        rom, gate = self.root / "game.z64", self.root / "ares.json"
        rom.write_bytes(b"qualified test ROM")
        gate.write_text(
            json.dumps({"passed": True, "Ares_only": True, "sha256": uploader.digest(rom)})
        )
        self.events = []

        def run(argv, **kwargs):
            self.events.append(argv[4])
            self.assertEqual(home.steps[ONE], OFF)
            if argv[4] == "download":
                Path(argv[6]).write_bytes(rom.read_bytes())

        def exchange(port, command, timeout):
            return {"SC64_command_accepted": True, "acknowledged": home.steps[ONE] == ON}

        power = ConsolePower("/mock/deployer", ONE, run=home.run, sleep=home.sleep)
        argv = [
            "update",
            "--rom",
            str(rom),
            "--ares-acceptance",
            str(gate),
            "--aux-port",
            "/mock/aux",
            "--output",
            str(self.root / "out"),
        ]
        with (
            patch.object(sys, "argv", argv),
            patch.object(startup, "ConsolePower", lambda *a, **k: power),
            patch.object(startup, "read_crash", lambda *a: None),
            patch.object(startup, "exchange", exchange),
            patch.object(startup.subprocess, "run", run),
            contextlib.redirect_stdout(io.StringIO()),
            contextlib.redirect_stderr(io.StringIO()),
        ):
            status = startup.main()
        receipt = json.loads(next((self.root / "out").glob("*/acceptance.json")).read_text())
        return status, receipt

    def test_success_records_confirmed_power_changes(self):
        home = FakeHome()
        status, receipt = self.update(home)
        self.assertEqual((status, receipt["passed"]), (0, True))
        self.assertEqual(self.events, ["upload", "download", "mv", "mv"])
        self.assertEqual([entry["wanted"] for entry in receipt["power"]], ["off", "on"])

    def test_unconfirmed_off_never_reaches_the_card(self):
        home = FakeHome()
        home.effects = ["hang"] * 3
        status, receipt = self.update(home)
        self.assertEqual((status, receipt["passed"]), (1, False))
        self.assertEqual(self.events, [])
        self.assertEqual(len(receipt["power"][0]["attempts"]), 3)


class RunnerTests(Base):
    def run_jobs(self, *jobs, name="out"):
        argv = ["run", "--output", str(self.root / name)]
        for job in jobs:
            argv += ["--job", *job]
        args = console.parser().parse_args(argv)
        with contextlib.redirect_stdout(io.StringIO()):
            return args.action(args), json.loads((self.root / name / "results.json").read_text())

    def job(self, code):
        (self.root / "job.py").write_text(
            f"import os, sys, pathlib; sys.path.insert(0, {str(TOOLS)!r})\n"
            "from hardware.cartridge_lock import CartridgeLock\n"
            "from local_config import settings\n"
            'port = settings()["SC64_PORT"]\n'
            'lock = CartridgeLock(port, "job").acquire()\n' + code
        )
        return f"{sys.executable} {self.root / 'job.py'} {{output}}"

    def test_jobs_get_their_own_settings_output_and_lock(self):
        os.environ.update(local_config.settings())  # Left over from a console 1 shell.
        command = self.job(
            "folder = pathlib.Path(sys.argv[1]); assert not list(folder.iterdir())\n"
            '(folder / "port").write_text(port); print("log of", port)'
        )
        status, results = self.run_jobs((str(self.one), command), (str(self.two), command))
        self.assertEqual((status, results["passed"]), (0, True))
        for name, port in (("local", ONE), ("local-n64-2", TWO)):
            self.assertEqual((self.root / "out" / name / "port").read_text(), port)
            self.assertEqual(Path(results["jobs"][name]["log"]).read_text(), f"log of {port}\n")
        for port in (ONE, TWO):
            with CartridgeLock(port, "released"):
                pass

    def test_jobs_run_at_the_same_time(self):
        command = self.job(
            'import time\nmine = pathlib.Path(sys.argv[1]); (mine / "here").touch()\n'
            'other = mine.parent / {"local": "local-n64-2", "local-n64-2": "local"}[mine.name] / "here"\n'
            "end = time.monotonic() + 20\n"
            "while not other.exists():\n  assert time.monotonic() < end; time.sleep(.02)\n"
        )
        self.assertEqual(self.run_jobs((str(self.one), command), (str(self.two), command))[0], 0)

    def test_either_failure_fails_the_run_and_keeps_both_results(self):
        for failing in (ONE, TWO):
            command = self.job(f"sys.exit(3 if port == {failing!r} else 0)")
            status, results = self.run_jobs(
                (str(self.one), command), (str(self.two), command), name=failing[-9:]
            )
            self.assertEqual((status, results["passed"]), (1, False))
            self.assertEqual(sorted(job["status"] for job in results["jobs"].values()), [0, 3])
        status, results = self.run_jobs(
            (str(self.one), "/mock/missing"), (str(self.two), self.job("")), name="missing"
        )
        self.assertEqual(status, 1)
        self.assertTrue(results["jobs"]["local-n64-2"]["passed"])

    def test_busy_console_stops_both_jobs(self):
        holder = LockTests.holder(self, TWO)
        command = self.job('pathlib.Path(sys.argv[1], "ran").touch()')
        with self.assertRaises(CartridgeBusy):
            self.run_jobs((str(self.one), command), (str(self.two), command))
        self.assertFalse((self.root / "out").exists())
        with CartridgeLock(ONE, "released"):
            pass
        holder.kill()

    child = LockTests.child

    def test_overlapping_consoles_and_used_folders_are_refused(self):
        true = "true"
        with self.assertRaisesRegex(ValueError, "settings name"):
            self.run_jobs((str(self.one), true), (str(self.one), true))
        other = self.root / "other.toml"
        other.write_text(self.one.read_text())
        with self.assertRaisesRegex(ValueError, "same cartridge"):
            self.run_jobs((str(self.one), true), (str(other), true))
        other.write_text(self.one.read_text().replace("SC64MOCK1", "SC64MOCK3"))
        with self.assertRaisesRegex(ValueError, "share a power shortcut"):
            self.run_jobs((str(self.one), true), (str(other), true))
        (self.root / "out").mkdir()
        with self.assertRaisesRegex(ValueError, "fresh output"):
            self.run_jobs((str(self.one), true), (str(self.two), true))

    def test_hold_command_shares_its_lock_and_refuses_others(self):
        script = self.root / "held.py"
        script.write_text(
            f"import os, sys; sys.path.insert(0, {str(TOOLS)!r})\n"
            "from hardware.cartridge_lock import CartridgeLock\n"
            'CartridgeLock(os.environ["SC64_PORT"], "inside").acquire()\n'
            'print("inside", flush=True); sys.stdin.read()'
        )
        process = subprocess.Popen(
            [
                sys.executable,
                str(TOOLS / "hardware/console.py"),
                "hold",
                "--note",
                "playing",
                "--",
                sys.executable,
                str(script),
            ],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,
        )
        try:
            self.assertIn("Holding", process.stdout.readline())
            self.assertEqual(process.stdout.readline(), "inside\n")
            with self.assertRaisesRegex(CartridgeBusy, "playing"):
                CartridgeLock(ONE, "test").acquire()
        finally:
            process.communicate("")
        self.assertEqual(process.returncode, 0)
        with CartridgeLock(ONE, "test"):
            pass


if __name__ == "__main__":
    unittest.main()
