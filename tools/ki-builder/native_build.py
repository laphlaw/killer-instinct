"""Build a private N64 ROM from the current Git commit with the native SDK."""

import argparse
from contextlib import closing
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

import announcer
import asset_folder
import native_helpers

ROOT = Path(__file__).resolve().parents[2]
WHEELS = ROOT / "build/native-wheels"
ROMS = {"summercart": "Killer-Instinct.z64", "everdrive": "Killer-Instinct-ED-v2.5.z64"}


def choose_voices(found, choice):
    if choice == "auto":
        return found
    if choice == "none":
        return {}
    slots = announcer.SLOTS if choice == "both" else [choice]
    missing = [announcer.SLOTS[name] for name in slots if name not in found]
    if missing:
        raise ValueError("Missing recognized recording(s): " + ", ".join(missing))
    return {name: found[name] for name in slots}


def environment(work, year):
    # Do not inherit Make overrides, arcade paths or machine-specific pack selections.
    env = {key: os.environ[key] for key in ("HOME", "PATH", "N64_SDK_ROOT") if key in os.environ}
    env.update(
        TMPDIR=str(work),
        GIT_CEILING_DIRECTORIES=str(work.parent),
        XDG_CONFIG_HOME=str(work / "config"),
        N64_ANNOUNCER_DIR="",
        KI_BUILDER_VOICES="1",  # explicit selection, including zero slots
        KI_BUILDER_YEAR=year,
        PYTHONNOUSERSITE="1",
        PYTHONUNBUFFERED="1",
        PIP_CONFIG_FILE=os.devnull,
        PIP_NO_INDEX="1",
        PIP_FIND_LINKS=WHEELS.as_uri(),
        PIP_NO_CACHE_DIR="1",
    )
    return env


def publish(rom, output):
    output.mkdir(parents=True, exist_ok=True)
    destination = output / rom.name
    with tempfile.TemporaryDirectory(dir=output) as stage:
        copy = Path(stage) / rom.name
        shutil.copyfile(rom, copy)
        copy.replace(destination)
    return destination


def check_boot(run, rom, ares):
    # Both targets link the same ELF basename. Ares writes stderr separately
    # in the disposable tree, so surface it before cleanup on a failed boot.
    try:
        run(
            sys.executable,
            "platform/n64/tools/report_size.py",
            "--rom",
            rom,
            "--elf",
            rom.parent / "Killer-Instinct.elf",
            "--ares",
            ares,
        )
    except subprocess.CalledProcessError:
        for log in (rom.parent.parent / "n64").glob("size-*-ares-stderr.log"):
            print(log.read_text(errors="replace")[-2000:], file=sys.stderr)
        raise


def build(args, bundle=None):
    if bundle:
        source = bundle / "source"
        if source != ROOT or Path(sys.prefix) != bundle:
            raise ValueError("Launch the bundled ki-build with its own Python runtime.")
        if any(c.isspace() for c in str(bundle)):
            raise ValueError("Keep the Mac prototype in a path without spaces.")
        helper_dir = bundle / "helpers"
    else:
        helper_dir = ROOT / "build/native-helpers"
    if not bundle and not WHEELS.is_dir():
        raise ValueError("Prepare build/native-wheels first. See docs/native-builder.md.")
    with closing(asset_folder.Selection(args.assets.resolve())) as selection:
        voices = choose_voices(selection.voices, args.voices)
        print("KI 2013 recordings:", ", ".join(voices) or "none", flush=True)
        parent = None if bundle else ROOT / "build"
        with tempfile.TemporaryDirectory(prefix="ki-", dir=parent) as directory:
            work = Path(directory)
            env = environment(work, args.year)
            if bundle:
                commit = (bundle / "revision").read_text().strip()
                shutil.copytree(source, work, dirs_exist_ok=True, symlinks=True)
                env.update(
                    PYTHONHOME=str(bundle),
                    PYTHONDONTWRITEBYTECODE="1",
                    HOME=str(work),
                    KI_MAC_BUNDLE=str(bundle),
                )
            else:
                commit = native_helpers.revision()
                native_helpers.export_source(work, commit)
            if bundle:
                helpers = helper_dir
            else:
                helpers = work / "helpers"
                helpers.mkdir()
                for name in (*native_helpers.PROGRAMS, native_helpers.LIBRARY, "manifest.json"):
                    src = helper_dir / name
                    if not src.is_file():
                        raise ValueError("Run python3 tools/ki-builder/native_helpers.py first.")
                    shutil.copy2(src, helpers / name)
            native_helpers.verify(helpers, commit)
            env["KI_NATIVE_HELPERS"] = str(helpers)
            print(f"Using prebuilt helpers for {commit[:12]}", flush=True)
            inputs = work / "inputs"
            inputs.mkdir()
            roms, disk = selection.arcade
            (inputs / "kinst.zip").symlink_to(roms)
            (inputs / "disk").symlink_to(disk)
            announcer.stage(work / "clips", voices)
            for slot in voices:
                announcer.convert(slot, work / "clips" / slot, work / "assets/generated/audio")

            def run(*command):
                subprocess.run(command, cwd=work, env=env, check=True)

            run(
                sys.executable,
                "tools/assets/setup.py",
                "--rom-dir",
                inputs,
                "--target",
                "n64",
                "--jobs",
                "4",
            )
            game = work / "build/n64-game"
            if not bundle:
                env["PATH"] = str(work / "build/asset-python/bin") + os.pathsep + env["PATH"]
            run("gmake", "-j4", "n64", f"N64_EVERDRIVE_V25={int(args.target == 'everdrive')}")
            rom = game / ROMS[args.target]
            if args.ares:
                check_boot(run, rom, args.ares.resolve())
            return publish(rom, args.output)


def main(bundle=None):
    parser = argparse.ArgumentParser(
        prog="ki-build",
        description=__doc__,
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
        epilog="For macOS prerequisites and offline wheel preparation, see docs/native-builder.md.",
    )
    parser.add_argument("--assets", required=True, type=Path, help="KI arcade and voice folder")
    parser.add_argument("--target", choices=ROMS, default="summercart", help="cartridge")
    parser.add_argument(
        "--voices",
        choices=["auto", "none", "both", *announcer.SLOTS],
        default="auto",
        help="KI 2013 calls. Auto includes every recognized call",
    )
    parser.add_argument(
        "--year", choices=["original", "2025"], default="2025", help="Ultra 64 intro"
    )
    parser.add_argument(
        "--output", type=Path, default=Path.cwd() if bundle else ROOT / "build/native", help="ROM destination directory"
    )
    parser.add_argument("--ares", type=Path, help="check boot heap with this Ares QA executable")
    args = parser.parse_args()
    if not args.assets.is_dir():
        parser.error("--assets must be a directory")
    try:
        print("Ready:", build(args, bundle))
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        parser.exit(1, f"ki-build: {error}\n")


if __name__ == "__main__":
    main(Path(os.environ["KI_MAC_BUNDLE"]) if "KI_MAC_BUNDLE" in os.environ else None)
