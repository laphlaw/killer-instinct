"""Windows access to the BennVenn Joey N64's existing virtual cartridge files."""

from contextlib import contextmanager
import ctypes
from dataclasses import dataclass
import mmap
import os
from pathlib import Path
import re
import subprocess
import sys
import time

from joey_image import SIZE, SAVE_SIZE, check_cart, check_ki

# Check both the volume label and the USB device behind its drive letter.
DISCOVER = r"""
$vol = @(Get-Volume | Where-Object FileSystemLabel -eq 'BENNVENN')
if ($vol.Count -ne 1 -or !$vol[0].DriveLetter) {throw 'Connect exactly one BENNVENN drive.'}
$letter = $vol[0].DriveLetter
$number = (Get-Partition -DriveLetter $letter).DiskNumber
$disk = Get-CimInstance Win32_DiskDrive -Filter "Index = $number"
if (!$disk -or $disk.PNPDeviceID -notlike 'USBSTOR\DISK&VEN_GD32&PROD_INTERNAL_FLASH*') {
    throw 'Unexpected USB device for BENNVENN.'
}
"""
EJECT = r"""
$drive = $letter + ':'
$shell = New-Object -ComObject Shell.Application
$shell.Namespace(17).ParseName($drive).InvokeVerb('Eject')
for ($i = 0; $i -lt 30; $i++) {
    Start-Sleep -Milliseconds 500
    if (!(Test-Path -LiteralPath ($drive + '\'))) { return }
}
throw 'Windows has not ejected Joey.'
"""


def powershell(command):
    if sys.platform != "win32":
        raise OSError("Joey requires Windows.")
    exe = Path(os.environ["SystemRoot"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
    result = subprocess.run(
        [
            str(exe),
            "-NoProfile",
            "-NonInteractive",
            "-Command",
            "$ErrorActionPreference='Stop'\n" + DISCOVER + command,
        ],
        capture_output=True,
        text=True,
        errors="replace",
        timeout=45,
        creationflags=subprocess.CREATE_NO_WINDOW,
    )
    if result.returncode:
        raise OSError(result.stderr.strip() or "Windows could not identify Joey.")
    return result.stdout.strip()


@dataclass(frozen=True)
class Cart:
    rom: Path
    save: Path
    identity: str
    header: bytes

    @property
    def label(self):
        return f"BENNVENN {self.rom}  /  64 MiB  /  CIC-6105  /  2 KiB EEPROM"

    def check_drive(self):
        if identity() != self.identity:
            raise OSError("The Joey drive changed. Stopping.")

    def eject(self):
        self.check_drive()
        letter = self.rom.drive[0]
        powershell(f"if ($letter -ne '{letter}') {{ throw 'Drive changed.' }}\n" + EJECT)


def slots(root):
    def slot(ext, size):
        files = [p for p in root.iterdir() if p.suffix.upper() == ext]
        if (
            len(files) != 1
            or files[0].is_symlink()
            or not files[0].is_file()
            or files[0].stat().st_size != size
        ):
            raise ValueError(f"Expected one {size}-byte {ext} slot on Joey.")
        return files[0]

    mode = (root / "MODE.TXT").read_bytes().splitlines()
    debug = {line.strip() for line in (root / "DEBUG.TXT").read_bytes().splitlines()}
    if not mode or mode[0].strip() != b"Z64":
        raise ValueError("Switch Joey to Z64 mode and reconnect.")
    if not all(
        line in debug
        for line in (
            b"Flash Capacity:0x04000000",
            b"Flash ID:0x017E",
            b"(16K) 2kbyte EEPROM Detected",
        )
    ):
        raise ValueError("Expected the Conker repro board with flash ID 017E and 16K EEPROM.")
    return slot(".Z64", SIZE), slot(".EEP", SAVE_SIZE)


def identity():
    value = powershell("Write-Output ($letter.ToString() + '|' + $disk.PNPDeviceID)")
    if not re.fullmatch(r"[A-Z]\|USBSTOR\\[^\r\n]+", value, re.I):
        raise OSError("Could not identify a unique Joey drive.")
    return value


def detect():
    drive = identity()
    rom, save = slots(Path(drive[0] + ":/"))
    header = read_slot(rom, 4096)
    check_cart(header)
    # Match the original Conker repro, or a cart we already programmed for KI.
    if header[16:24] != bytes.fromhex("30C7AC507704072D"):
        try:
            check_ki(header)
        except ValueError as error:
            raise ValueError("Expected the tested Conker repro or a KI reflash.") from error
    return Cart(rom, save, drive, header)


@contextmanager
def open_slot(path, writing):
    import msvcrt
    from ctypes import wintypes

    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    create = kernel.CreateFileW
    create.argtypes = [
        wintypes.LPCWSTR,
        wintypes.DWORD,
        wintypes.DWORD,
        ctypes.c_void_p,
        wintypes.DWORD,
        wintypes.DWORD,
        wintypes.HANDLE,
    ]
    create.restype = wintypes.HANDLE
    # OPEN_EXISTING only. Exclusive write-through writes, uncached reads.
    handle = create(
        str(path),
        0x40000000 if writing else 0x80000000,
        0 if writing else 3,
        None,
        3,
        0x80000000 if writing else 0x20000000,
        None,
    )
    if handle == wintypes.HANDLE(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    flags = os.O_BINARY | (os.O_WRONLY if writing else os.O_RDONLY)
    try:
        fd = msvcrt.open_osfhandle(handle, flags)
    except Exception:
        kernel.CloseHandle(wintypes.HANDLE(handle))
        raise
    with os.fdopen(fd, "wb" if writing else "rb", buffering=0) as stream:
        yield stream


def read_slot(path, size, progress=None):
    # Windows FILE_FLAG_NO_BUFFERING requires a sector-aligned buffer.
    with open_slot(path, False) as stream, mmap.mmap(-1, size) as buffer:
        if progress:
            progress("Verifying ROM", 0, size)
        chunk = 1024 * 1024 if progress else size
        with memoryview(buffer) as view:
            for start in range(0, size, chunk):
                with view[start : start + chunk] as block:
                    if stream.readinto(block) != len(block):
                        raise OSError(f"Short read from {path}.")
                    if progress:
                        progress("Verifying ROM", start + len(block), size)
        return buffer[:]


def write_slot(path, data, log, progress=None):
    with open_slot(path, True) as stream:
        if os.fstat(stream.fileno()).st_size != len(data):
            raise OSError("Cartridge slot size changed.")
        if progress:
            progress("Writing ROM", 0, len(data))
        for start in range(0, len(data), 65536):
            block = data[start : start + 65536]
            if stream.write(block) != len(block):
                raise OSError(f"Short write to {path} at byte {start}.")
            if progress:
                progress("Writing ROM", start + len(block), len(data))
            elif (start + len(block)) % (4 * 1024 * 1024) == 0:
                log(f"Written {(start + len(block)) // (1024 * 1024)} of 64 MiB")
        os.fsync(stream.fileno())
    time.sleep(3)
