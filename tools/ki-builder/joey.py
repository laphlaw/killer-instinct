"""Two separate Joey actions shared by Windows KI Builder and its CLI."""

from hashlib import sha256
from pathlib import Path
import sys
import tempfile
from threading import Lock

import joey_image as image
import joey_windows as device


def prepare(source, output, log):
    log("Looking for a Conker reproduction cart in Joey…")
    cart = device.detect()
    log(cart.label)
    destination = output.resolve() / image.OUTPUT
    if destination.is_symlink():
        raise ValueError("Refusing to replace a symbolic link.")
    if destination.drive == cart.rom.drive or destination == source.resolve():
        raise ValueError("Use a separate local output folder, away from Joey and the input ROM.")
    if source.stat().st_size > image.SIZE:
        raise ValueError("KI ROM exceeds 64 MiB.")
    data = image.prepare(source.read_bytes(), cart.header)
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        staged = Path(tmp) / image.OUTPUT
        staged.write_bytes(data)
        if staged.read_bytes() != data:
            raise OSError("Failed to verify the local Joey image.")
        staged.replace(destination)
    log(f"Prepared {destination}")
    log(f"SHA-256: {sha256(data).hexdigest()}")
    log("Test this exact file in Ares before flashing. The cartridge is unchanged.")
    return destination


def plan(path, log=None):
    """Snapshot the local input before confirmation. Never write the selected file."""
    path = path.resolve(strict=True)
    size = path.stat().st_size
    if size > image.SIZE:
        raise ValueError("KI ROM exceeds 64 MiB.")
    cart = device.detect()
    if cart.rom.drive == path.drive:
        raise ValueError("Select a KI ROM stored on your PC, outside Joey.")
    if size == image.SIZE:
        data = image.load_image(path)
        action = "Verified Joey image. No conversion needed."
    else:
        data = image.prepare(path.read_bytes(), cart.header)
        action = "Converted standard KI to CIC-6105 in memory. Original file unchanged."
    if log:
        log(f"{path.name}: {action}")
    return cart, data


def warning(cart, erase):
    save = "ERASE all EEPROM saves" if erase else "keep EEPROM saves"
    return f"{cart.label}\n\nReplace the entire ROM and {save}? No backup will be made."


class FlashCancelled(Exception):
    pass


class FlashControl:
    """Serialize a UI stop request with the worker's final EEPROM decision."""

    def __init__(self):
        self.lock = Lock()
        self.cancelled = False
        self.finished = False

    def cancel(self):
        with self.lock:
            if self.finished:
                return False
            self.cancelled = True
            return True

    def check(self, *, finish=False):
        with self.lock:
            if self.cancelled:
                raise FlashCancelled(
                    "Flash cancelled. The ROM may be incomplete. Do not boot the cartridge. "
                    "Flash it again from the beginning. EEPROM erase skipped."
                )
            if finish:
                self.finished = True


def flash(cart, data, tested, erase, log, progress=None, control=None):
    digest = sha256(data).hexdigest()
    if digest != tested.lower():
        raise ValueError("SHA-256 does not match the Ares-tested image. Nothing written.")
    log("Checking Joey again. Keep it connected through verification.")
    if device.detect() != cart:
        raise ValueError("Joey or cartridge changed. Nothing written.")
    save = device.read_slot(cart.save, image.SAVE_SIZE)
    if control:
        control.check()
    log(f"Writing {digest} to {cart.rom}")
    device.write_slot(cart.rom, data, log, progress, control)
    if control:
        control.check()
    log("Verifying all 64 MiB directly from the cartridge…")
    if device.read_slot(cart.rom, image.SIZE, progress, control) != data:
        raise OSError("ROM readback failed. EEPROM erase skipped. Do not boot this cartridge.")
    if device.read_slot(cart.save, image.SAVE_SIZE) != save:
        raise OSError("EEPROM changed during the ROM write. Stopped before erasing.")
    if erase:
        cart.check_drive()
    if control:
        control.check(finish=True)
    if erase:
        log("Clearing and verifying EEPROM…")
        blank = b"\xff" * image.SAVE_SIZE
        device.write_slot(cart.save, blank, log)
        if device.read_slot(cart.save, image.SAVE_SIZE) != blank:
            raise OSError("ROM verified but EEPROM did not clear.")
        if device.read_slot(cart.rom, 0x120000) != data[:0x120000]:
            raise OSError("ROM prefix changed after clearing EEPROM. Do not boot this cartridge.")
    log("ROM verified. EEPROM " + ("cleared." if erase else "preserved."))


def options(parser, action):
    action.add_argument(
        "--prepare-joey",
        type=Path,
        metavar="KI.z64",
        help="prepare a local 6105 image using the connected Conker repro",
    )
    action.add_argument(
        "--flash-joey",
        type=Path,
        metavar="KI.z64",
        help="flash a standard or prepared KI ROM and verify it (prompts before writing)",
    )
    parser.add_argument(
        "--ares-tested",
        metavar="SHA256",
        help="skip the prompt only for this final Joey SHA-256 tested in Ares",
    )
    parser.add_argument(
        "--erase-eeprom",
        action="store_true",
        help="erase all cartridge saves after verifying the Joey ROM",
    )


def console_progress(stage, done, total):
    width = 30
    filled = done * width // total
    bar = "#" * filled + "-" * (width - filled)
    print(
        f"\r{stage} [{bar}] {done * 100 // total:3d}%",
        end="\n" if done == total else "",
        flush=True,
    )


def run(args):
    def log(line):
        print(line, flush=True)

    if not args.flash_joey and (args.erase_eeprom or args.ares_tested is not None):
        raise ValueError("--erase-eeprom and --ares-tested require --flash-joey.")
    if not args.prepare_joey and not args.flash_joey:
        return False
    if args.target != "summercart" or args.include_menu or args.ares:
        raise ValueError("Run Joey separately from the ROM build and menu options.")
    if args.prepare_joey:
        prepare(args.prepare_joey, args.output, log)
    else:
        cart, data = plan(args.flash_joey, log)
        tested = args.ares_tested
        if tested is None:
            tested = sha256(data).hexdigest()
            log(warning(cart, args.erase_eeprom))
            log(f"Final Joey SHA-256: {tested}")
            try:
                answer = input("Type FLASH to overwrite this cartridge: ")
            except EOFError:
                answer = ""
            if answer.strip() != "FLASH":
                raise ValueError("Cancelled. Nothing written.")
        else:
            log(cart.label)
        flash(
            cart,
            data,
            tested,
            args.erase_eeprom,
            log,
            console_progress if sys.stdout.isatty() else None,
        )
    return True
