"""Switch one N64's outlet and confirm the result with its cartridge.

macOS Shortcuts can hang, and a killed call may still land, so each call has a
time limit and only the cartridge decides whether the switch happened.
"""

import subprocess
import time

from hardware.cartridge_lock import CartridgeBusy, CartridgeLock
from hardware.sc64_config import settings
from local_config import console_files, same_cartridge

SHORTCUTS = "/usr/bin/shortcuts"
SHORTCUT_TIMEOUT = 30
SETTLE = 7
LATE_SWITCH = 20
ATTEMPTS = 3
INFO_TIMEOUT = 15
READS = 3
STATES = {"Power off": "off", "Compare algorithm": "on"}


class PowerError(RuntimeError):
    pass


def cic_step(deployer, port, run):
    try:
        result = run(
            [str(deployer), "-p", port, "info"],
            capture_output=True,
            text=True,
            stdin=subprocess.DEVNULL,
            timeout=INFO_TIMEOUT,
        )
    except (OSError, subprocess.TimeoutExpired):
        return None
    if result.returncode:
        return None
    for line in result.stdout.splitlines():
        name, _, value = line.partition(":")
        if name.strip() == "Current CIC step":
            return value.strip()
    return None


def read_state(deployer, port, reads=READS, *, run=subprocess.run, sleep=time.sleep):
    """Return 'on', 'off', or None when the cartridge confirms neither."""
    for read in range(reads):
        if read:
            sleep(2)
        state = STATES.get(cic_step(deployer, port, run))
        if state:
            return state
    return None


class ConsolePower:
    """Power control for the console that holds the cartridge at `port`.

    The shortcuts come from the local settings, which must describe the same
    cartridge, unless both are given.
    """

    def __init__(self, deployer, port, *, off=None, on=None, run=subprocess.run, sleep=time.sleep):
        self.deployer = str(deployer)
        self.port = port
        self.run = run
        self.sleep = sleep
        self.log = []
        if bool(off) != bool(on):
            raise ValueError("Supply both power shortcuts or neither")
        if not off:
            config = settings()
            if not config.get("SC64_PORT") or not same_cartridge(port, config["SC64_PORT"]):
                raise ValueError(
                    "The power shortcuts in the local settings belong to a different "
                    "cartridge than the selected port"
                )
            off, on = config.get("SC64_POWER_OFF_SHORTCUT"), config.get("SC64_POWER_ON_SHORTCUT")
        if not off or not on or off == on:
            raise ValueError(
                "Configure separate SC64_POWER_OFF_SHORTCUT and SC64_POWER_ON_SHORTCUT values"
            )
        self.shortcuts = {"off": off, "on": on}
        self.others = []
        for path, values in console_files():
            names = {
                values[key]
                for key in ("SC64_POWER_OFF_SHORTCUT", "SC64_POWER_ON_SHORTCUT")
                if key in values
            }
            if same_cartridge(port, values["SC64_PORT"]):
                if names and names != {off, on}:
                    raise ValueError(f"{path} gives this cartridge different power shortcuts")
            elif names & {off, on}:
                raise ValueError(f"{path} uses the same power shortcuts for another cartridge")
            else:
                self.others.append((path.stem, values["SC64_PORT"]))

    def check_shortcuts(self):
        available = self.run(
            [SHORTCUTS, "list"],
            capture_output=True,
            text=True,
            check=True,
            stdin=subprocess.DEVNULL,
            timeout=SHORTCUT_TIMEOUT,
        ).stdout.splitlines()
        for name in self.shortcuts.values():
            if name not in available:
                raise ValueError(f"Missing Home shortcut: {name}")

    def state(self, port=None, reads=READS):
        return read_state(self.deployer, port or self.port, reads, run=self.run, sleep=self.sleep)

    def _switch(self, name):
        try:
            status = self.run(
                [SHORTCUTS, "run", name],
                capture_output=True,
                text=True,
                stdin=subprocess.DEVNULL,
                timeout=SHORTCUT_TIMEOUT,
            ).returncode
        except subprocess.TimeoutExpired:
            status = "timed out"
        self.sleep(SETTLE)
        if status != 0:
            self.sleep(LATE_SWITCH)
        return status

    def _read_other(self, port, since=None):
        """Read another console only while nothing else uses it.

        Returns its state and the read's lock token. The state is 'used' when
        another run has it now or had it after the `since` read.
        """
        try:
            with CartridgeLock(port, "power check", brief=True) as lock:
                if since and lock.previous.get("token") != since:
                    return "used", None
                return self.state(port, 1), lock.read().get("token")
        except CartridgeBusy:
            return "used", None

    def set(self, wanted):
        """Reach 'on' or 'off', or raise PowerError. Returns a receipt entry."""
        name = self.shortcuts[wanted]
        with CartridgeLock(self.port, f"power {wanted}"):
            entry = dict(wanted=wanted, before=self.state(), attempts=[], others={})
            self.log.append(entry)
            if entry["before"] == wanted:
                entry["skipped"] = True
                return entry
            others = [[label, port, *self._read_other(port)] for label, port in self.others]
            for attempt in range(ATTEMPTS):
                status = self._switch(name)
                state = self.state()
                entry["attempts"].append(dict(status=status, state=state))
                for other in others:
                    label, port, before, token = other
                    after = None
                    if before in ("on", "off"):
                        after, other[3] = self._read_other(port, token)
                        if after == "used":
                            other[2] = after
                    entry["others"][label] = dict(before=before, after=after)
                    if before in ("on", "off") and after not in (before, "used"):
                        raise PowerError(
                            f'"{name}" may have switched another console: {label} read '
                            f"{before} before and {after or 'nothing usable'} after. Stop and check the outlets"
                        )
                if state == wanted:
                    return entry
                if status == 0 and attempt + 1 < ATTEMPTS:
                    self.sleep(LATE_SWITCH)
            raise PowerError(
                f'"{name}" failed {ATTEMPTS} times; the cartridge did not confirm power {wanted}. '
                f"Attempts: {entry['attempts']}. Check the outlet and the console switch"
            )

    def off(self):
        return self.set("off")

    def on(self):
        return self.set("on")
