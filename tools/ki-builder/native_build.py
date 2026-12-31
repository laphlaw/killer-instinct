"""Build a private N64 ROM from the current Git commit with the native SDK."""

import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import time
from contextlib import closing
from pathlib import Path

import announcer
import asset_folder
import native_helpers
from builder_paths import MENU_NAME, publish_outputs, tool_cache

ROOT = Path(__file__).resolve().parents[2]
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
    env = native_helpers.host_environment()
    if "N64_SDK_ROOT" in os.environ:
        env["N64_SDK_ROOT"] = os.environ["N64_SDK_ROOT"]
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
        PIP_NO_CACHE_DIR="1",
    )
    return env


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


def prepare_sdk(args, bundle):
    import native_sdk

    root = native_sdk.prepare(bundle, args.cache, args.offline)
    os.environ["N64_SDK_ROOT"] = str(root)
    return root


def stage_input(source, destination):
    if os.name == "nt":
        shutil.copyfile(source, destination)
    else:
        destination.symlink_to(source)


def build(args, bundle=None):
    if bundle:
        source = bundle / "source"
        if source != ROOT or Path(sys.prefix) != bundle:
            raise ValueError("Launch the bundled ki-build with its own Python runtime.")
        if any(c.isspace() for c in str(bundle)):
            raise ValueError("Keep the Mac prototype in a path without spaces.")
    with closing(asset_folder.Selection(args.assets.resolve())) as selection:
        voices = choose_voices(selection.voices, args.voices)
        if bundle and getattr(args, "cache", None):
            prepare_sdk(args, bundle)
        parent = None
        if not bundle:
            import native_setup

            with selection.arcade[1].open("rb") as disk:
                if disk.read(8) == b"MComprHD" and not shutil.which("chdman"):
                    raise ValueError(
                        "Install chdman to use this CHD, or supply the extracted disk."
                    )
            install = native_setup.prepare(args)
            parent = getattr(args, "work_parent", ROOT / "build")
            parent.mkdir(exist_ok=True)
        print("KI 2013 recordings:", ", ".join(voices) or "none", flush=True)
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
                helpers = bundle / "helpers"
            else:
                env.update(
                    PIP_FIND_LINKS=install.wheels.as_uri(),
                    N64_SDK_ROOT=install.sdk.as_posix(),
                    N64_GCCPREFIX=install.compiler.as_posix(),
                    PATH=str(install.compiler / "bin") + os.pathsep + env["PATH"],
                )
                if install.media_bin:
                    env["PATH"] = str(install.media_bin) + os.pathsep + env["PATH"]
                commit = native_helpers.revision()
                native_helpers.export_source(work, commit)
                helpers = work / "helpers"
                helpers.mkdir()
                for name in (*native_helpers.PROGRAMS, native_helpers.LIBRARY, "manifest.json"):
                    src = install.helpers / name
                    if not src.is_file():
                        raise ValueError(f"Missing cached helper {name}. Run ki-build --setup.")
                    shutil.copy2(src, helpers / name)
            native_helpers.verify(helpers, commit, None if bundle else install.sdk)
            env["KI_NATIVE_HELPERS"] = str(helpers)
            print(f"Using prebuilt helpers for {commit[:12]}", flush=True)
            menu = None
            if not bundle and args.include_menu:
                import native_menu

                menu = native_menu.build(args, install.compiler, work)
            inputs = work / "inputs"
            inputs.mkdir()
            roms, disk = selection.arcade
            stage_input(roms, inputs / "kinst.zip")
            stage_input(disk, inputs / "disk")
            announcer.stage(work / "clips", voices)
            for slot in voices:
                announcer.convert(
                    slot,
                    work / "clips" / slot,
                    work / "assets/generated/audio",
                    portable=True,
                    env=env,
                )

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
                venv_bin = "Scripts" if os.name == "nt" else "bin"
                env["PATH"] = str(work / "build/asset-python" / venv_bin) + os.pathsep + env["PATH"]
            make = "gmake" if shutil.which("gmake") else "make"
            flags = () if bundle else install.make_flags
            run(make, "-j4", *flags, "n64", f"N64_EVERDRIVE_V25={int(args.target == 'everdrive')}")
            rom = game / ROMS[args.target]
            if args.ares:
                check_boot(run, rom, args.ares.resolve())
            destination = args.output / rom.name
            publish_outputs(rom, destination, menu)
            return destination


def main(bundle=None, *, prepare_host=None, bootstrap_seconds=0, managed=False):
    started = time.monotonic() - bootstrap_seconds
    root = ROOT
    if managed:
        import builder_source

        root = builder_source.ROOT
    bootstrap = not bundle or "KI_SDK_CACHE" in os.environ
    parser = argparse.ArgumentParser(
        prog=Path(sys.argv[0]).name if managed else "ki-build",
        description="Build a private N64 ROM from your arcade files.",
        allow_abbrev=False,
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
        epilog="The first run downloads pinned SDK sources." if bootstrap else None,
    )
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--assets", type=Path, help="KI arcade and voice folder")
    windows_joey = sys.platform == "win32" and not bundle
    if windows_joey:
        import joey

        joey.options(parser, action)
    if bootstrap:
        action.add_argument(
            "--setup", action="store_true", help="prepare the SDK without building a ROM"
        )
        parser.add_argument(
            "--cache",
            type=Path,
            default=Path(os.environ["KI_SDK_CACHE"]) if bundle else tool_cache(),
            help="native tool cache directory",
        )
        parser.add_argument("--offline", action="store_true", help="require an existing SDK cache")
    if not bundle:
        parser.add_argument("--method", choices=("native", "docker"), default="native")
        parser.add_argument(
            "--include-menu", action="store_true", help="also build the patched SummerCart64 menu"
        )
        if managed:
            parser.add_argument(
                "--pinned", action="store_true", help="use the packaged preview revision"
            )
        action.add_argument(
            "--check",
            action="store_true",
            help="check host tools (packaged native check verifies game source)"
            if managed
            else "check host tools without downloading",
        )
        if not managed:
            parser.add_argument("--toolchain", type=Path, help="use an installed N64 GCC prefix")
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
        "--output",
        type=Path,
        default=Path.cwd() if bundle else root / ("output" if managed else "build/native"),
        help="ROM destination directory",
    )
    if managed:
        parser.set_defaults(toolchain=None, ares=None)
    else:
        parser.add_argument(
            "--ares", type=Path, help="check boot heap with this Ares QA executable"
        )
    args = parser.parse_args()
    if not bundle and sum(s.split("=")[0] == "--method" for s in sys.argv[1:]) > 1:
        parser.error("Choose only one build method")
    if args.assets is not None and not args.assets.is_dir():
        parser.error("--assets must be a directory")
    if not bundle and args.include_menu and (args.target != "summercart" or not args.assets):
        parser.error("--include-menu requires a SummerCart64 ROM build")
    try:
        if windows_joey and joey.run(args):
            return
        if (
            not bundle
            and sys.platform == "darwin"
            and args.method == "native"
            and not args.offline
            and not args.check
            and not args.toolchain
        ):
            import mac_tools

            mac_tools.interactive_setup()
        if managed or (not bundle and args.method == "docker"):
            import builder_cli

            rom = builder_cli.run(args, choose_voices)
            if rom is None:
                return
        else:
            if prepare_host:
                prepare_host(args)
            if not bundle and args.check:
                import native_setup

                native_setup.check(args)
                print("Tool cache:", args.cache.resolve())
                print("Host checks passed")
                return
            if bootstrap and args.setup:
                if bundle:
                    print("SDK ready:", prepare_sdk(args, bundle))
                else:
                    import native_setup

                    native_setup.prepare(args)
                    print("Ready to build")
                return
            rom = build(args, bundle)
        # The Linux launcher publishes the staged file outside the sandbox.
        if os.environ.get("KI_LINUX_SANDBOX") != "1":
            if not bundle and args.include_menu:
                print("Menu:", rom.with_name(MENU_NAME))
            print("Ready:", rom)
            with rom.open("rb") as stream:
                print("SHA-256:", hashlib.file_digest(stream, "sha256").hexdigest())
            minutes, seconds = divmod(int(time.monotonic() - started), 60)
            hours, minutes = divmod(minutes, 60)
            print(f"Build time: {hours:02d}:{minutes:02d}:{seconds:02d} (hh:mm:ss)")
    except (ValueError, OSError, RuntimeError, subprocess.SubprocessError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main(Path(os.environ["KI_MAC_BUNDLE"]) if "KI_MAC_BUNDLE" in os.environ else None)
