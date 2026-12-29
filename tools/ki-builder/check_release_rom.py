"""Build both cartridges from the release commit and play through VS in Ares."""

import argparse
from contextlib import closing, contextmanager
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import uuid
import zipfile

import announcer
import asset_folder
import builder
from builder_source import ROOT

sys.path.insert(0, str(ROOT / "platform/n64/tools"))
from ares import Ares, DEFAULT_ARES  # noqa: E402
from check_current_controls import play  # noqa: E402
from report_size import limits  # noqa: E402

RECEIPT = ROOT / "build/builder/rom-check.json"


def verify(rom, executable):
    if not __debug__:
        raise RuntimeError("Run without Python optimization so gameplay assertions are enabled")
    digest = hashlib.sha256(rom.read_bytes()).hexdigest()
    report = dict(sha256=digest, rom_bytes=rom.stat().st_size, tests=[])
    qa = Ares(
        str(rom),
        f"builder-{digest[:8]}-{uuid.uuid4().hex[:8]}",
        executable=executable,
        save_dir=rom.parent,
    )
    print(f"Testing {rom.name} in Ares. Log at {qa.log_path}", flush=True)
    try:
        play(qa, report, False, versus_only=True)
    finally:
        qa.close()
    report["boot_heap_free"] = int(report["ready"]["heap_free"])
    failures = limits(report)
    if failures:
        raise RuntimeError(", ".join(failures))
    if hashlib.sha256(rom.read_bytes()).hexdigest() != digest:
        raise RuntimeError("ROM changed during verification")
    print(f"{rom.name} passed with {report['boot_heap_free']} bytes free at boot", flush=True)
    report["passed"] = True
    return report


def require_receipt(commit):
    receipt = json.loads(RECEIPT.read_text()) if RECEIPT.is_file() else {}
    carts = receipt.get("cartridges", {})
    if (
        receipt.get("commit") != commit
        or set(carts) != {"summercart", "everdrive"}
        or not all(result.get("passed") is True for result in carts.values())
    ):
        raise RuntimeError(
            "Run tools/ki-builder/check_release_rom.py for this commit before packaging"
        )


@contextmanager
def release_inputs(inputs):
    """Use the app's selection rules, with both optional calls required for release."""
    with closing(asset_folder.Selection(inputs)) as selection:
        missing = [
            announcer.REFERENCES[slot]["source"]["name"]
            for slot in announcer.SLOTS
            if slot not in selection.voices
        ]
        if missing:
            raise ValueError("Missing or unrecognized release recordings: " + ", ".join(missing))
        yield selection


def check(inputs, executable):
    if not executable.is_file():
        raise FileNotFoundError(f"Missing Ares QA executable at {executable}")
    if subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT):
        raise RuntimeError("Run the release check from a clean checkout")
    commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    RECEIPT.parent.mkdir(parents=True, exist_ok=True)
    RECEIPT.unlink(missing_ok=True)
    results = {}
    with (
        release_inputs(inputs) as selection,
        tempfile.TemporaryDirectory(dir=RECEIPT.parent) as tmp,
    ):
        source = Path(tmp)
        archive = source / "source.zip"
        subprocess.run(
            ["git", "-c", "core.autocrlf=false", "archive", "--format=zip", "-o", archive, commit],
            cwd=ROOT,
            check=True,
        )
        with zipfile.ZipFile(archive) as tree:
            tree.extractall(source)
        folder = source / "build/inputs"
        builder.prepare(folder, selection.arcade)
        announcer.stage(folder / "sources/selected-voices", selection.voices)

        def send(event, value):
            if event == "log":
                print(value, end="", flush=True)

        for target in builder.TARGETS:
            job = builder.Build(
                target, selection.arcade, send, voices=selection.voices, narration_2025=True
            )
            if not job.docker:
                raise RuntimeError("Docker with Compose is required")
            job.compose(source, folder)
            results[job.service] = verify(source / "output" / job.output.name, executable)
    RECEIPT.write_text(json.dumps(dict(commit=commit, cartridges=results), indent=2) + "\n")
    require_receipt(commit)
    print(f"Release check passed for {commit}. Receipt at {RECEIPT}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inputs", type=Path, required=True)
    parser.add_argument("--ares", type=Path, default=DEFAULT_ARES)
    args = parser.parse_args()
    check(args.inputs.resolve(), args.ares.resolve())
