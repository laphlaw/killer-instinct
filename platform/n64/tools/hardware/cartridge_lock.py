"""One lock per SummerCart, held for every upload, SD access or power change.

The kernel drops the lock when its last holder exits, so a crash cannot leave
it behind. A second run fails at once and names the holder.
"""

from datetime import datetime, timezone
import fcntl
import hashlib
import json
import os
from pathlib import Path
import sys
import time
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "tools"))
from local_config import cartridge_serial

# Lets a child of the holder use the cartridge: "<lock id>=<token>" entries.
TOKENS = "KI_N64_LOCK_TOKENS"
BRIEF_WAIT = 20
_held = {}


class CartridgeBusy(RuntimeError):
    pass


def state_dir():
    home = os.environ.get("XDG_STATE_HOME") or Path.home() / ".local/state"
    return Path(home).expanduser() / "ki-port" / "n64-locks"


def lock_id(port):
    """Name the lock by USB serial, so every port form of a cartridge shares it.

    A port that names no serial is identified by its device path instead.
    """
    serial = cartridge_serial(port)
    if serial:
        return serial
    device = os.path.realpath(port.removeprefix("serial://"))
    return "device-" + hashlib.sha256(device.encode()).hexdigest()[:16]


def _tokens():
    entries = os.environ.get(TOKENS, "").split(",")
    return dict(entry.split("=", 1) for entry in entries if "=" in entry)


def _set_tokens(tokens):
    if tokens:
        os.environ[TOKENS] = ",".join(f"{key}={value}" for key, value in tokens.items())
    else:
        os.environ.pop(TOKENS, None)


class CartridgeLock:
    """Reentrant within a process and its children. Use one per operation.

    A brief lock covers a short read. Another run waits for it to finish
    instead of failing.
    """

    def __init__(self, port, purpose, *, brief=False):
        self.id = lock_id(port)
        self.purpose = purpose
        self.brief = brief
        self.fd = None
        self.previous = {}

    @property
    def path(self):
        return state_dir() / f"{self.id}.lock"

    @property
    def fds(self):
        """Pass these to a child that must keep the lock if this process dies."""
        fd = _held.get(self.id, [None])[0]
        return () if fd is None else (fd,)

    @property
    def token(self):
        return f"{self.id}={_tokens()[self.id]}"

    def read(self):
        try:
            return json.loads(self.path.read_text())
        except (OSError, ValueError):
            return {}

    def describe(self):
        holder = self.read()
        return (
            f"{holder.get('purpose', 'another run')} (process {holder.get('pid', 'unknown')}, "
            f"since {holder.get('since', 'unknown')})"
        )

    def acquire(self):
        if self.id in _held:
            _held[self.id][1] += 1
            return self
        state_dir().mkdir(mode=0o700, parents=True, exist_ok=True)
        fd = os.open(self.path, os.O_RDWR | os.O_CREAT | os.O_CLOEXEC, 0o600)
        try:
            deadline = time.monotonic() + BRIEF_WAIT
            while True:
                try:
                    fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    break
                except BlockingIOError:
                    holder = self.read()
                    token = _tokens().get(self.id)
                    if token and holder.get("token") == token:
                        os.close(fd)
                        fd = None
                        _held[self.id] = [None, 1]
                        return self
                    if not holder.get("brief") or time.monotonic() >= deadline:
                        raise CartridgeBusy(
                            f"Cartridge {self.id} is in use by {self.describe()}. "
                            "Nothing was changed"
                        ) from None
                time.sleep(0.2)
            self.previous = self.read()
            token = uuid.uuid4().hex
            record = dict(
                pid=os.getpid(),
                purpose=self.purpose,
                token=token,
                brief=self.brief,
                since=datetime.now(timezone.utc).isoformat(timespec="seconds"),
            )
            os.ftruncate(fd, 0)
            os.pwrite(fd, (json.dumps(record) + "\n").encode(), 0)
        except BaseException:
            if fd is not None:
                os.close(fd)
            raise
        _held[self.id] = [fd, 1]
        _set_tokens({**_tokens(), self.id: token})
        return self

    def release(self):
        entry = _held[self.id]
        entry[1] -= 1
        if entry[1]:
            return
        del _held[self.id]
        if entry[0] is not None:
            tokens = _tokens()
            tokens.pop(self.id, None)
            _set_tokens(tokens)
            # Not LOCK_UN, which would also end the hold of a child using fds.
            os.close(entry[0])

    __enter__ = acquire

    def __exit__(self, *error):
        self.release()
