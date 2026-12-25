#!/usr/bin/env python3
"""Build the Ares QA app used by the automated N64 tests.

With no --source, fetch the upstream Ares commit pinned in
platform/n64/tools/ares/upstream.json into build/tools/ares-upstream,
apply the patches listed there, and build the app on macOS with CMake's
macos preset and Xcode. With --source, apply the same patches to an
existing unpatched Ares checkout and restore its files afterwards.

--large-rom-logging adds an optional QA-only patch that keeps ISViewer
logging for oversized ROMs. That variant defaults to its own bundle and
never replaces the app configured by ARES_QA.
"""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
PATCH_DIR = ROOT / "platform/n64/tools/ares"
PIN = PATCH_DIR / "upstream.json"
CACHE = ROOT / "build/tools/ares-upstream"
DEFAULT_OUTPUT = ROOT / "build/tools/ares-ki-qa.app"
BUNDLE_EXECUTABLE = Path("Contents/MacOS/ares")
MIN_CMAKE = (3, 28)


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def fail(message):
    sys.exit(f"build_ares_qa: {message}")


def run(command, **kwargs):
    return subprocess.run(command, check=True, text=True, **kwargs)


def git(source, *args, **kwargs):
    return run(["git", "-C", str(source), *args], **kwargs)


def check_tools():
    if sys.platform != "darwin":
        fail("the QA app is built with Xcode, so this needs macOS")
    if not shutil.which("git"):
        fail("git was not found on PATH")
    cmake = shutil.which("cmake")
    if not cmake:
        fail("cmake was not found on PATH; install CMake 3.28 or newer")
    version = subprocess.run([cmake, "--version"], capture_output=True, text=True).stdout
    found = re.search(r"(\d+)\.(\d+)", version)
    if not found or tuple(map(int, found.groups())) < MIN_CMAKE:
        fail(f"CMake 3.28 or newer is required, found: {version.strip() or 'unknown'}")
    xcode = subprocess.run(["xcodebuild", "-version"], capture_output=True, text=True)
    if xcode.returncode != 0:
        fail(
            "Xcode is required (the macos preset uses the Xcode generator). Install Xcode, "
            "then run: sudo xcode-select -s /Applications/Xcode.app/Contents/Developer\n"
            + (xcode.stderr or xcode.stdout).strip()
        )


def fetch_pinned(pin, log):
    """Check out the pinned upstream commit in the cache, discarding local edits."""
    commit = pin["commit"]
    if not (CACHE / ".git").exists():
        CACHE.mkdir(parents=True, exist_ok=True)
        git(CACHE, "init", "-q")
    head = subprocess.run(
        ["git", "-C", str(CACHE), "rev-parse", "-q", "--verify", f"{commit}^{{commit}}"],
        capture_output=True,
        text=True,
    )
    if head.returncode != 0:
        print(f"Fetching Ares {commit[:12]} from {pin['url']}", flush=True)
        try:
            git(CACHE, "fetch", "--depth", "1", pin["url"], commit, stdout=log, stderr=log)
        except subprocess.CalledProcessError:
            fail(f"could not fetch {commit} from {pin['url']}; see {log.name}")
    # Restores files left patched by an interrupted run. Untracked build
    # outputs, such as build_local and .deps, are kept.
    git(CACHE, "checkout", "-q", "--detach", "--force", commit, stdout=log, stderr=log)
    return CACHE


def touched_files(source, patch):
    out = git(source, "apply", "--numstat", str(patch), capture_output=True).stdout
    return [line.split("\t", 2)[2] for line in out.splitlines() if line.strip()]


def apply_patches(source, patches, log):
    for patch in patches:
        check = subprocess.run(
            ["git", "-C", str(source), "apply", "--check", str(patch)],
            capture_output=True,
            text=True,
        )
        if check.returncode != 0:
            fail(
                f"{patch.name} does not apply to {source}.\n"
                "--source needs an unpatched Ares checkout at the commit in "
                f"{PIN.relative_to(ROOT)}.\n" + check.stderr.strip()
            )
        git(source, "apply", str(patch), stdout=log, stderr=log)


def build(source, jobs, log):
    build_dir = source / "build_local"
    if not (build_dir / "CMakeCache.txt").exists():
        print("Configuring Ares (macos preset)", flush=True)
        command = ["cmake", "--preset", "macos", "-S", str(source), "-B", str(build_dir)]
        try:
            run(command, stdout=log, stderr=subprocess.STDOUT)
        except subprocess.CalledProcessError:
            fail(f"CMake configure failed; see {log.name}")
    print("Building Ares desktop-ui (Release)", flush=True)
    command = [
        "cmake",
        "--build",
        str(build_dir),
        "--config",
        "Release",
        "--target",
        "desktop-ui",
        "-j",
        str(jobs),
    ]
    try:
        run(command, stdout=log, stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError:
        fail(f"Ares build failed; see {log.name}")
    return command, build_dir / "desktop-ui/Release/ares.app"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--source",
        type=Path,
        help="Unpatched Ares checkout to build instead of the pinned upstream commit",
    )
    parser.add_argument("--output", type=Path, help="Destination .app bundle")
    parser.add_argument("--large-rom-logging", action="store_true")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    args = parser.parse_args()

    pin = json.loads(PIN.read_text())
    patches = [PATCH_DIR / name for name in pin["patches"]]
    if args.large_rom_logging:
        patches.append(PATCH_DIR / pin["large_rom_logging_patch"])
    default_output = DEFAULT_OUTPUT
    if args.large_rom_logging:
        default_output = default_output.with_name("ares-ki-large-qa.app")
    output = (args.output or default_output).expanduser().resolve()
    installed_binary = (
        Path(os.environ.get("ARES_QA") or DEFAULT_OUTPUT / BUNDLE_EXECUTABLE).expanduser().resolve()
    )
    if args.large_rom_logging:
        if output == DEFAULT_OUTPUT.resolve():
            fail("large-ROM QA must not replace the regular QA bundle")
        if output == installed_binary or output in installed_binary.parents:
            fail("large-ROM QA must not replace the QA app set by ARES_QA")
    check_tools()
    installed_sha = (
        sha(installed_binary) if args.large_rom_logging and installed_binary.exists() else None
    )

    output.parent.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
    evidence = output.parent / "ares-qa-builds" / stamp
    evidence.mkdir(parents=True)
    log_path = evidence / "build.log"
    receipt = {
        "upstream": pin["url"],
        "pinned_commit": pin["commit"],
        "output": str(output),
        "large_rom_logging": args.large_rom_logging,
        "patches": {patch.name: sha(patch) for patch in patches},
        "builder_sha256": sha(Path(__file__)),
        "installed_qa_before": installed_sha,
        "build_log": str(log_path),
        "built": False,
    }
    originals = {}
    with log_path.open("w") as log:
        if args.source:
            source = args.source.expanduser().resolve()
            if not (source / "desktop-ui").is_dir():
                fail(f"{source} is not an Ares source checkout")
        else:
            source = fetch_pinned(pin, log)
        receipt["source"] = str(source)
        receipt["source_commit"] = git(
            source, "rev-parse", "HEAD", capture_output=True
        ).stdout.strip()
        if receipt["source_commit"] != pin["commit"]:
            print(
                f"Note: {source} is at {receipt['source_commit'][:12]}, "
                f"not the pinned {pin['commit'][:12]}",
                flush=True,
            )
        relatives = sorted({f for patch in patches for f in touched_files(source, patch)})
        for relative in relatives:
            if not (source / relative).is_file():
                fail(f"{relative} is missing from {source}")
            originals[relative] = (source / relative).read_bytes()
            backup = evidence / "before" / relative
            backup.parent.mkdir(parents=True, exist_ok=True)
            backup.write_bytes(originals[relative])
        receipt["source_before"] = {
            relative: hashlib.sha256(data).hexdigest() for relative, data in originals.items()
        }
        try:
            apply_patches(source, patches, log)
            receipt["source_patched"] = {relative: sha(source / relative) for relative in relatives}
            receipt["build_command"], bundle = build(source, args.jobs, log)
            if not (bundle / BUNDLE_EXECUTABLE).exists():
                fail(f"the build did not produce {bundle / BUNDLE_EXECUTABLE}")
            # Preserve the signed SDL framework's versioned symlinks on macOS.
            subprocess.run(
                ["/usr/bin/rsync", "-a", "--force", f"{bundle}/", f"{output}/"], check=True
            )
            receipt.update(
                built=True,
                binary=str(output / BUNDLE_EXECUTABLE),
                binary_sha256=sha(output / BUNDLE_EXECUTABLE),
            )
        finally:
            for relative, data in originals.items():
                (source / relative).write_bytes(data)
            receipt["source_restored"] = {
                relative: sha(source / relative) for relative in relatives
            }
            receipt["source_restored_exactly"] = (
                receipt["source_before"] == receipt["source_restored"]
            )
            if installed_sha is not None:
                receipt["installed_qa_after"] = sha(installed_binary)
                receipt["installed_qa_unchanged"] = installed_sha == receipt["installed_qa_after"]
            (evidence / "build.json").write_text(json.dumps(receipt, indent=2) + "\n")
            output.with_suffix(".build.json").write_text(json.dumps(receipt, indent=2) + "\n")
    if not receipt["source_restored_exactly"]:
        fail("could not restore the Ares source files")
    if installed_sha is not None and not receipt["installed_qa_unchanged"]:
        fail("the QA app set by ARES_QA changed")
    print(
        json.dumps(
            {
                key: receipt[key]
                for key in [
                    "built",
                    "binary",
                    "binary_sha256",
                    "source_commit",
                    "large_rom_logging",
                    "source_restored_exactly",
                ]
            },
            indent=2,
        )
    )
    print(f'export ARES_QA="{output / BUNDLE_EXECUTABLE}"')


if __name__ == "__main__":
    main()
