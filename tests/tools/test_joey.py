"""Exercise the Windows Joey workflow without connecting a USB device."""

from contextlib import redirect_stderr, redirect_stdout
import gc
from hashlib import sha256
import io
from pathlib import Path, PureWindowsPath
import sys
import tempfile
import time
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/ki-builder"))
import joey
import joey_image as image
import joey_windows as device
import native_build
import builder_source  # noqa: F401 - load host urllib before simulating other platforms


class JoeyTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.log = Mock()
        self.cart = Mock(rom=PureWindowsPath("Z:/GAME.Z64"), save=PureWindowsPath("Z:/GAME.EEP"))
        self.detect = self.enterContext(patch.object(device, "detect", return_value=self.cart))
        self.read = self.enterContext(patch.object(device, "read_slot"))
        self.write = self.enterContext(patch.object(device, "write_slot"))

    def test_round_trip(self):
        raw = bytearray(0x101000)
        raw[:4] = bytes.fromhex("80371240")
        raw[8:12] = bytes.fromhex("80000400")
        raw[0x20:0x30] = b"Killer Instinct\0"
        raw[0x3C:0x40] = b"ED\0."
        raw[image.IPL] = b"L" * 4032
        header = bytearray(raw[:4096])
        header[image.IPL] = b"C" * 4032
        self.cart.header = header
        source = self.root / "Killer-Instinct.z64"
        source.write_bytes(raw)
        with self.assertRaisesRegex(ValueError, "6105"):
            image.prepare(raw, header)
        self.enterContext(patch.object(image, "CIC_6105", sha256(header[image.IPL]).hexdigest()))
        self.enterContext(patch.object(image, "LIBDRAGON", sha256(raw[image.IPL]).hexdigest()))
        self.enterContext(
            patch.object(image, "LIBDRAGON_BOOT", sha256(raw[0x40:0x1038]).hexdigest())
        )
        path = joey.prepare(source, self.root, self.log)
        with patch.object(image, "prepare", side_effect=AssertionError("double conversion")):
            cart, data = joey.plan(path)
        direct_cart, direct = joey.plan(source, self.log)
        self.assertIs(direct_cart, self.cart)
        self.assertEqual(sha256(direct).digest(), sha256(data).digest())
        self.assertIs(cart, self.cart)
        self.assertEqual(source.read_bytes(), raw)
        self.assertEqual(len(data), image.SIZE)
        self.assertEqual(data[16:24].hex(), "59371457c4422c4e")
        self.assertEqual(data[0x1038 : len(raw)], raw[0x1038:])
        self.assertEqual(data[len(raw) + 256 : len(raw) + 0x10C0], raw[image.IPL])
        self.assertEqual(data[-1], 255)
        with path.open("r+b") as stream:
            stream.seek(0x1100)
            stream.write(b"x")
        with self.assertRaisesRegex(ValueError, "Invalid Joey"):
            joey.plan(path)
        self.write.assert_not_called()

    def test_slots(self):
        (self.root / "MODE.TXT").write_text("Z64\n")
        (self.root / "DEBUG.TXT").write_text(
            "Flash Capacity:0x04000000\nFlash ID:0x017E\n(16K) 2kbyte EEPROM Detected\n"
        )
        rom = self.root / "GAME.Z64"
        with rom.open("wb") as stream:
            stream.truncate(image.SIZE)
        save = self.root / "GAME.EEP"
        save.write_bytes(bytes(image.SAVE_SIZE))
        self.assertEqual(device.slots(self.root), (rom, save))
        (self.root / "other.z64").touch()
        with self.assertRaises(ValueError):
            device.slots(self.root)
        (self.root / "DEBUG.TXT").write_text("Flash ID:0xFFFF")
        with self.assertRaisesRegex(ValueError, "017E"):
            device.slots(self.root)

    def test_changed_cart_or_unconfirmed_image_never_writes(self):
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            joey.flash(self.cart, b"KI", "wrong", True, self.log)
        self.detect.return_value = Mock()
        with self.assertRaisesRegex(ValueError, "changed"):
            joey.flash(self.cart, b"KI", sha256(b"KI").hexdigest(), True, self.log)
        self.write.assert_not_called()

    def test_failed_readback_never_erases_or_ejects(self):
        self.read.side_effect = [b"save", b"bad"]
        with self.assertRaisesRegex(OSError, "readback"):
            joey.flash(self.cart, b"KI", sha256(b"KI").hexdigest(), True, self.log)
        self.write.assert_called_once_with(self.cart.rom, b"KI", self.log, None)
        self.cart.eject.assert_not_called()

    def test_drive_change_before_save_erase(self):
        self.read.side_effect = [b"save", b"KI", b"save"]
        self.cart.check_drive.side_effect = OSError("disconnected")
        with self.assertRaisesRegex(OSError, "disconnected"):
            joey.flash(self.cart, b"KI", sha256(b"KI").hexdigest(), True, self.log)
        self.write.assert_called_once_with(self.cart.rom, b"KI", self.log, None)
        self.cart.eject.assert_not_called()

    def test_preserve_and_erase(self):
        for erase in [False, True]:
            self.write.reset_mock()
            self.cart.eject.reset_mock()
            blank = bytes([255]) * 2048
            self.read.side_effect = [b"save", b"KI", b"save", blank, b"KI"]
            joey.flash(self.cart, b"KI", sha256(b"KI").hexdigest(), erase, self.log)
            self.assertEqual(self.write.call_count, 2 if erase else 1)
            if erase:
                self.write.assert_called_with(self.cart.save, blank, self.log)
            self.cart.eject.assert_called_once()

    def cli(self, *flags):
        with patch.object(sys, "argv", ["KI-Builder-CLI", *flags]), redirect_stderr(io.StringIO()):
            native_build.main(managed=True)

    def test_direct_cli_confirmation(self):
        with (
            patch.object(sys, "platform", "win32"),
            patch.object(joey, "plan", return_value=(self.cart, b"KI")),
            patch.object(joey, "flash") as flash,
            patch("builtins.input", side_effect=["no", EOFError(), "FLASH"]) as prompt,
            redirect_stdout(io.StringIO()) as output,
        ):
            for _ in range(2):
                with self.assertRaises(SystemExit) as error:
                    self.cli("--flash-joey", "game.z64")
                self.assertNotEqual(error.exception.code, 0)
                flash.assert_not_called()
            self.cli("--flash-joey", "game.z64", "--erase-eeprom")
            self.assertEqual(prompt.call_count, 3)
            self.assertIn("ERASE all EEPROM", output.getvalue())
            self.assertEqual(
                flash.call_args.args[:4], (self.cart, b"KI", sha256(b"KI").hexdigest(), True)
            )

    def test_windows_only_and_explicit_confirmation(self):
        for platform in ("darwin", "linux", "win32"):
            with patch.object(sys, "platform", platform), redirect_stdout(io.StringIO()) as output:
                with self.assertRaises(SystemExit):
                    self.cli("--help")
                self.assertEqual("--flash-joey" in output.getvalue(), platform == "win32")
        with patch.object(sys, "platform", "win32"):
            for args in (
                ["--flash-joey", "file"],
                ["--check", "--erase-eeprom"],
                ["--prepare-joey", "file", "--flash-joey", "file"],
            ):
                with self.assertRaises(SystemExit) as error:
                    self.cli(*args)
                self.assertNotEqual(error.exception.code, 0)
            with patch.object(joey, "prepare") as prepare:
                self.cli("--prepare-joey", "KI.z64", "--output", str(self.root))
                prepare.assert_called_once()
            with (
                patch.object(joey, "plan", return_value=(self.cart, b"KI")),
                patch.object(joey, "flash") as flash,
                redirect_stdout(io.StringIO()),
            ):
                self.cli("--flash-joey", "file", "--ares-tested", "abc")
                self.assertFalse(flash.call_args.args[3])
        self.detect.assert_not_called()


@unittest.skipUnless(sys.platform == "win32", "Requires Windows file APIs")
class WindowsIO(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.log = Mock()

    def test_window_confirmation(self):
        try:
            import tkinter as tk
        except ImportError:
            self.skipTest("Tk is unavailable in this Python")
        import builder_window
        import joey_window

        root = tk.Tk()
        root.withdraw()
        # Finalize Tk images on the UI thread before subprocess reader threads start.
        self.addCleanup(gc.collect)
        self.addCleanup(root.destroy)
        builder_window.apply_theme(root)
        dialog = joey_window.JoeyWindow(root, self.root)
        panel = dialog.window.winfo_children()[0]
        labels = [str(w["text"]) for w in panel.winfo_children() if "text" in w.keys()]
        self.assertTrue(any("Insert your Conker reproduction cartridge" in t for t in labels))
        self.assertFalse(any("Z64 mode" in t or "Prepare" in t for t in labels))

        def choose_and_wait():
            dialog.select()
            deadline = time.monotonic() + 5
            while dialog.busy:
                self.assertLess(time.monotonic(), deadline)
                root.update()
                time.sleep(0.02)

        self.assertFalse(dialog.erase.get())
        with (
            patch.object(dialog, "choose", return_value="fixture.z64"),
            patch.object(joey, "plan", return_value=(Mock(label="TEST CART"), b"TEST")),
            patch.object(joey, "flash", return_value=None) as flash,
            patch.object(joey_window.messagebox, "askyesno", return_value=False) as ask,
        ):
            choose_and_wait()
            flash.assert_not_called()
            self.assertEqual(ask.call_args.kwargs["default"], "no")
            self.assertIn("keep EEPROM", ask.call_args.args[1])

            def simulate(cart, data, digest, erase, report, progress):
                progress("Writing ROM", image.SIZE // 2, image.SIZE)
                progress("Verifying ROM", image.SIZE, image.SIZE)
                report("Joey ejected. Safe to unplug.")

            flash.side_effect = simulate
            ask.return_value = True
            dialog.erase.set(True)
            choose_and_wait()
            self.assertIn("ERASE", ask.call_args.args[1])
            self.assertTrue(flash.call_args.args[3])
            self.assertEqual(dialog.progress["value"], 100)
            self.assertIn("Safe to unplug", dialog.status["text"])
            self.assertFalse(dialog.erase.get())

    def test_windows_discovery_and_eject_with_simulated_powershell_devices(self):
        # Shadow all hardware calls in a child shell. This must never invoke
        # the real storage cmdlets or Shell.Application on a connected device.
        fake = r"""
function Get-Volume { [pscustomobject]@{FileSystemLabel='BENNVENN';DriveLetter=[char]'Z'} }
function Get-Partition { [pscustomobject]@{DiskNumber=5} }
function Get-CimInstance {
    [pscustomobject]@{PNPDeviceID='USBSTOR\DISK&VEN_GD32&PROD_INTERNAL_FLASH&REV_1'}
}
function New-Object { throw 'Unexpected COM request' }
"""
        with patch.object(device, "DISCOVER", fake + device.DISCOVER):
            ident = device.identity()
            self.assertTrue(ident.startswith("Z|USBSTOR"))
            with patch.object(device, "EJECT", "if ($letter -ne 'Z') {throw 'wrong drive'}"):
                device.Cart(Path("Z:/game.z64"), Path("Z:/game.eep"), ident, b"").eject()
        with patch.object(
            device, "DISCOVER", fake.replace("VEN_GD32", "VEN_OTHER") + device.DISCOVER
        ):
            with self.assertRaisesRegex(OSError, "Unexpected USB"):
                device.identity()

    def test_uncached_io_on_temporary_files(self):
        for size in (image.SAVE_SIZE, image.SIZE):
            slot = self.root / "slot.bin"
            slot.write_bytes(bytes(size))
            data = b"test" * (size // 4)
            with patch.object(device.time, "sleep"):
                device.write_slot(slot, data, self.log)
            self.assertEqual(device.read_slot(slot, size), data)
            self.assertEqual(slot.read_bytes(), data)
            if size == image.SIZE:
                events = []

                def record(stage, done, total):
                    events.append((stage, done, total))

                with patch.object(device.time, "sleep"):
                    device.write_slot(slot, data, self.log, record)
                self.assertEqual(device.read_slot(slot, size, record), data)
                for stage in ("Writing ROM", "Verifying ROM"):
                    values = [n for label, n, total in events if label == stage and total == size]
                    self.assertGreater(len(values), 1)
                    self.assertEqual(values, sorted(set(values)))
                    self.assertEqual(values[-1], size)
        with self.assertRaises(OSError):
            device.write_slot(self.root / "missing.bin", b"test", self.log)


if __name__ == "__main__":
    unittest.main()
