#!/usr/bin/env python3
"""Bounded Linux pack-integrity and real-process diagnostics regressions.

Uses the built native executable and private metadata copies/hard-linked immutable
media. Does not alter shipped inputs, user records or the running Steam game.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import resource
import shutil
import signal
import subprocess
import tempfile
import time


def wait_ready(process, runs):
    for _ in range(150):
        for path in runs.glob("run-*"):
            log = path / "runtime.log"
            if log.exists() and "DIAGNOSTICS ready" in log.read_text(errors="replace"):
                return path
        if process.poll() is not None:
            raise AssertionError("Diagnostic child exited before ready")
        time.sleep(0.02)
    raise AssertionError("Diagnostic startup deadline")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--executable", type=Path, required=True)
    p.add_argument("--resources", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()
    exe, resources = a.executable.resolve(), a.resources.resolve()
    a.out.mkdir(parents=True, exist_ok=False)
    result = {
        "passed": False,
        "executable_sha256": hashlib.sha256(exe.read_bytes()).hexdigest(),
        "checks": [],
    }
    with tempfile.TemporaryDirectory(dir=a.out) as temp:
        temp = Path(temp)
        env = dict(os.environ, KI_RESOURCES=str(resources), XDG_DATA_HOME=str(temp / "data"))
        private = temp / "resources"

        def copy_file(src, dst):
            return shutil.copy2(src, dst) if str(src).endswith(".json") else os.link(src, dst)

        shutil.copytree(
            resources / "presentation", private / "presentation", copy_function=copy_file
        )
        base = [
            str(exe),
            "--headless",
            "--mute",
            "--ticks",
            "1",
            "--assets",
            str(resources / "assets"),
        ]
        changed_env = dict(env, KI_RESOURCES=str(private))
        good = subprocess.run(base, env=changed_env, capture_output=True)
        assert good.returncode == 0, good.stderr[-1000:]
        result["checks"].append("Private complete packaged preset/media accepted")
        plan = private / "presentation/plans/remastered.json"
        original = json.loads(plan.read_text())
        cue = next(
            key
            for key, value in original["music"].items()
            if value.get("provider") == "replacement"
        )
        for name, field, value, expected in [
            ("hash", "sha256", "0" * 64, "Changed media SHA256"),
            ("traversal", "file", "../escape.wav", "Parent traversal"),
            ("gain", "gain_db", 1000, "Invalid audio gain"),
        ]:
            doc = json.loads(json.dumps(original))
            doc["music"][cue][field] = value
            plan.write_text(json.dumps(doc))
            run = subprocess.run(base, env=changed_env, capture_output=True)
            (a.out / (name + ".log")).write_bytes(run.stdout + run.stderr)
            assert run.returncode == 2 and expected in run.stderr.decode(), (
                name,
                run.stderr[-1000:],
            )
            result["checks"].append(name + " rejected at the intended validation boundary")
        plan.write_text(json.dumps(original))
        runs = temp / "runs"
        runs.mkdir()
        for i in range(11):
            path = runs / f"run-2000-{i:02d}"
            path.mkdir()
            (path / "metadata.json").write_text(
                json.dumps({"diagnostics_schema": 1, "pid": 2147483647})
            )
        active = runs / "run-1999-active"
        active.mkdir()
        (active / "metadata.json").write_text(
            json.dumps({"diagnostics_schema": 1, "pid": os.getpid()})
        )
        fifo = temp / "inputs"
        os.mkfifo(fifo)
        command = [
            str(exe),
            "--headless",
            "--mute",
            "--lab",
            "--ticks",
            "601",
            "--replay",
            str(fifo),
            "--diagnostics-dir",
            str(runs),
        ]
        child = subprocess.Popen(command, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            run = wait_ready(child, runs)
            assert active.exists() and len(list(runs.glob("run-*"))) == 11
            meta = json.loads((run / "metadata.json").read_text())
            assert meta["executable_sha256"] == result["executable_sha256"]
            for name, size in [
                ("runtime.log", 2 * 1024 * 1024 + 1),
                ("events.csv", 4 * 1024 * 1024 + 1),
            ]:
                with (run / name).open("r+b") as f:
                    f.truncate(size)
            with fifo.open("w") as f:
                f.write("0 0\n" * 601)
            child.communicate(timeout=30)
            assert child.returncode == 0
            assert (run / "runtime.log.previous").stat().st_size >= 2 * 1024 * 1024
            assert (run / "events.csv.previous").stat().st_size >= 4 * 1024 * 1024
            assert (run / "finished.json").exists() and (run / "process-exit.txt").exists()
            checkpoints = list(run.glob("checkpoint-*.state"))
            assert len(checkpoints) == 2
            for path in checkpoints:
                context = json.loads(Path(str(path) + ".json").read_text())
                assert context["state_sha256"] == hashlib.sha256(path.read_bytes()).hexdigest()
            result["checks"].append(
                "Real child metadata/SHA, bounded rotation, ten-run retention with live-run protection, two checkpoint identities and clean finish"
            )
        finally:
            if child.poll() is None:
                child.kill()
                child.communicate()
        faultroot = temp / "fault-runs"

        def no_core():
            resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

        command = [
            str(exe),
            "--headless",
            "--mute",
            "--ticks",
            "1",
            "--replay",
            str(fifo),
            "--diagnostics-dir",
            str(faultroot),
        ]
        child = subprocess.Popen(
            command, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, preexec_fn=no_core
        )
        try:
            run = wait_ready(child, faultroot)
            os.kill(child.pid, signal.SIGABRT)
            child.communicate(timeout=10)
            assert (
                child.returncode == -signal.SIGABRT
                and "fatal_signal=6 pc=" in (run / "fault.txt").read_text()
            )
            assert not (run / "finished.json").exists()
            result["checks"].append(
                "Real SIGABRT keeps the fatal signal and fault witness without a false clean finish"
            )
        finally:
            if child.poll() is None:
                child.kill()
                child.communicate()
    result["passed"] = True
    (a.out / "report.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
