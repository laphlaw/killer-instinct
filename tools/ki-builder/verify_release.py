"""Verify a clean release commit on macOS before tagging or packaging."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

import check_release_rom
from builder_source import ROOT

RECEIPT = ROOT / "build/verification/release.json"
SUITES = ["verify-common", "verify-macos", "verify-n64", "verify-n64-size", "verify-n64-perf"]


def clean_head():
    commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    if subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT):
        raise RuntimeError("Release verification requires a clean checkout")
    return commit


def result(commit):
    return dict(commit=commit, suites=SUITES, passed=True)


def require_release(commit):
    if not RECEIPT.is_file() or json.loads(RECEIPT.read_text()) != result(commit):
        raise RuntimeError(f"Run gmake verify-release for {commit} before tagging or packaging")
    check_release_rom.require_receipt(commit)
    if clean_head() != commit:
        raise RuntimeError("Release commit changed")


def run():
    if sys.platform != "darwin":
        raise RuntimeError("Run verify-release on macOS")
    RECEIPT.unlink(missing_ok=True)
    commit = clean_head()
    inputs = os.environ.get("RELEASE_INPUTS")
    if not inputs or not Path(inputs).is_dir():
        raise RuntimeError("Set RELEASE_INPUTS to the private Builder inputs directory")

    # Give each suite its own make goal. Don't propagate dry-run, ignore-errors
    # or baseline acceptance flags into the release checks.
    env = os.environ.copy()
    for key in ("MAKEFLAGS", "MFLAGS", "GNUMAKEFLAGS", "MAKEOVERRIDES", "PYTHONOPTIMIZE"):
        env.pop(key, None)
    for metric in ("PERF", "SIZE"):
        for action in ("ACCEPT", "RECORD"):
            env.pop(f"N64_{metric}_{action}", None)
    for suite in SUITES:
        subprocess.run([env.get("RELEASE_MAKE", "gmake"), suite], cwd=ROOT, env=env, check=True)
    check_release_rom.check(
        Path(inputs).resolve(), Path(check_release_rom.DEFAULT_ARES).expanduser().resolve()
    )
    check_release_rom.require_receipt(commit)
    if clean_head() != commit:
        raise RuntimeError("Release commit changed during verification")
    RECEIPT.parent.mkdir(parents=True, exist_ok=True)
    tmp = RECEIPT.with_suffix(".tmp")
    tmp.write_text(json.dumps(result(commit), indent=2) + "\n")
    tmp.replace(RECEIPT)
    print(f"Release verification passed for {commit}. Saved {RECEIPT}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Only validate existing results")
    args = parser.parse_args()
    try:
        if args.check:
            require_release(clean_head())
        else:
            run()
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))
