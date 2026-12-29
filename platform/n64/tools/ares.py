"""Process/log/command helper for the locally patched Ares QA emulator."""

import hashlib
import json
import os
from pathlib import Path
import queue
import re
import subprocess
import threading
import time
import warnings

ROOT = Path(__file__).resolve().parents[3]
# Explicit input for older checks that require the direct-to-fight diagnostic ROM.
COMPAT_ROM = ROOT / "build/n64/ki-compat.z64"
# The QA build: $ARES_QA, else where build_ares_qa.py puts it.
DEFAULT_ARES = os.environ.get("ARES_QA") or str(
    ROOT / "build/tools/ares-ki-qa.app/Contents/MacOS/ares"
)


def check_qa_build(executable):
    """Warn when a managed QA app was replaced or a patch changed."""
    binary = Path(executable).resolve()
    bundle = binary.parent.parent.parent
    if bundle.suffix != ".app":
        return
    receipt = bundle.with_suffix(".build.json")
    patches = Path(__file__).with_name("ares")
    pin = json.loads((patches / "upstream.json").read_text())
    try:
        built = json.loads(receipt.read_text())
    except (OSError, ValueError):
        warnings.warn(f"Cannot verify Ares QA patches without a valid {receipt}", stacklevel=2)
        return
    if (
        built.get("binary_sha256") != hashlib.sha256(binary.read_bytes()).hexdigest()
        or built.get("source_commit") != pin["commit"]
        or any(
            built.get("patches", {}).get(name)
            != hashlib.sha256((patches / name).read_bytes()).hexdigest()
            for name in pin["patches"]
        )
    ):
        warnings.warn(
            f"{bundle} differs from the pinned Ares QA build. Check ARES_QA or rebuild with "
            "platform/n64/tools/build_ares_qa.py.",
            stacklevel=2,
        )


class Ares:
    def __init__(
        self, rom, label="ki", extra_args=(), executable=None, run_for_ms=600000, *, save_dir=None
    ):
        rom = (ROOT / "build/n64" / rom).resolve(strict=True)
        if not rom.is_file():
            raise FileNotFoundError(f"N64 ROM is not a file: {rom}")
        (ROOT / "build/n64").mkdir(parents=True, exist_ok=True)
        self.command_file = ROOT / "build/n64" / f"{label}-command.txt"
        self.command_file.unlink(missing_ok=True)
        self.log_path = ROOT / "build/n64" / f"{label}-ares.log"
        self.log = self.log_path.open("w")
        self.stderr_path = ROOT / "build/n64" / f"{label}-ares-stderr.log"
        self.stderr = self.stderr_path.open("w")
        self.lines, self.events = [], queue.Queue()
        # Ares rewrites Recent entries on exit. Give every run a private copy.
        self.settings_file = ROOT / "build/n64" / f"{label}-settings.bml"
        self.settings_file.write_bytes(
            (ROOT / "platform/n64/tools/ares-stage-check.bml").read_bytes()
        )
        saves = save_dir or os.environ.get("ARES_SAVE_DIR")
        save_args = ("--setting", f"Paths/Saves={Path(saves).resolve()}/") if saves else ()
        executable = str(Path(executable or DEFAULT_ARES).expanduser())
        if not Path(executable).is_file():
            raise FileNotFoundError(
                f"No Ares QA build at {executable}. Run platform/n64/tools/build_ares_qa.py "
                "or set ARES_QA to its executable."
            )
        check_qa_build(executable)
        self.args = [
            executable,
            "--settings-file",
            str(self.settings_file),
            "--setting",
            "General/HomebrewMode=true",
            "--setting",
            "Nintendo64/ExpansionPak=true",
            "--headless",
            "--quit-when-done",
            "--run-for-ms",
            str(run_for_ms),
            "--screenshot-command-file",
            str(self.command_file),
            *save_args,
            *extra_args,
            "--system",
            "Nintendo 64",
            str(rom),
        ]
        self.process = subprocess.Popen(
            self.args, stdout=subprocess.PIPE, stderr=self.stderr, text=True, bufsize=1
        )
        self.thread = threading.Thread(target=self._drain, daemon=True)
        self.thread.start()

    def _drain(self):
        for line in self.process.stdout:
            self.log.write(line)
            self.log.flush()
            line = line.rstrip("\n")
            self.lines.append(line)
            self.events.put(line)

    def command(self, value):
        bad = re.match(
            r"input (?:press|hold|release) (?:p[1-4]:)?d-(up|down|left|right)(?: |$)", value
        )
        if bad:
            raise ValueError("Ares injection uses " + bad[1] + ", not d-" + bad[1])
        deadline = time.monotonic() + 10
        while self.command_file.exists():
            if time.monotonic() > deadline:
                raise TimeoutError("Ares command not consumed")
            if self.process.poll() is not None:
                raise RuntimeError("Ares exited")
            time.sleep(0.02)
        tmp = self.command_file.with_suffix(".tmp")
        tmp.write_text(value)
        tmp.replace(self.command_file)

    def wait(self, prefix, predicate=lambda state: True, timeout=60):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                line = self.events.get(timeout=min(1, max(0.001, deadline - time.monotonic())))
            except queue.Empty:
                if self.process.poll() is not None:
                    raise RuntimeError("Ares exited: " + str(self.process.returncode))
                continue
            if "ASSERTION FAILED:" in line or "CPU EXCEPTION" in line:
                raise RuntimeError("N64 runtime failure: " + line + "; log: " + str(self.log_path))
            if line.startswith(prefix):
                state = {k: float(v) for k, v in re.findall(r"(\w+)=(-?[\d.]+)", line)}
                if predicate(state):
                    return state
        raise TimeoutError(prefix + " not seen; recent log: " + "\n".join(self.lines[-6:]))

    def enable_ui_capture(self):
        """New UI sessions default to normal playback; explicitly arm QA hashes."""
        self.command("input release all")
        self.command("input hold p1:z 600000")
        self.command("input hold p1:a 600000")
        state = self.wait("UI_CAPTURE ", timeout=60)
        assert state["enabled"] == 1, state
        self.command("input release all")

    def close(self):
        if self.process.poll() is None:
            # The QA build has no quit command: it would save a screenshot
            # named "quit" in the working folder.
            self.process.terminate()
            self.process.wait(timeout=5)
        self.thread.join(timeout=2)
        self.log.close()
        self.stderr.close()
