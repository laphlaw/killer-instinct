#!/usr/bin/env python3
"""Make the game assets from a folder of your own Killer Instinct arcade files.

    gmake setup  # with ASSET_DIR in local.toml
    python3 tools/assets/setup.py --rom-dir /path/to/kinst

The folder is a MAME "kinst" set: the v1.5d boot ROM ki-l15d.u98, the eight
sound ROMs u10-l1 .. u36-l1, and the hard disk, as kinst.chd or an extracted
kinst.raw. Files are recognized by their contents, so their names and any
.zip around them do not matter. The command:

1. checks each file by hash and names any that is missing, damaged or from
   another version of the game;
2. copies them to build/arcade/kinst and extracts the disk to
   build/arcade/kinst.raw, where the build finds them;
3. installs the Python packages in tools/assets/requirements.txt in
   build/asset-python, leaving the system Python alone;
4. runs the asset rules and encodes the N64 FMVs, then lists any build
   input that has no tool yet.

With --ki2-rom-dir naming your MAME kinst2 folder (Killer Instinct 2 v1.4:
the boot ROM ki2-l14.u98, the eight sound ROMs and kinst2.chd), it checks and
copies those files the same way, to build/arcade/kinst2 and kinst2.raw, and
makes the KI2 stage pack with build_ki2_stage_pack.py.

It also makes the optional music and announcer packs from recordings that are
not in the arcade game, if you put them in sources/ki2013 (Killer Instinct
(2013) announcer files) and sources/soundtrack (soundtrack recordings), or name
other folders with --ki2013-dir and --soundtrack-dir. Files are matched by
contents. It prints, for each pack, how many files it found and which are
missing. The music pack is made from what is found, and the original music
plays for the rest. The desktop announcer pack requires all its recordings.
N64-only setup skips the soundtrack folder and music pack.
The N64 uses either available call and plays the arcade voice for the other.
See docs/content-packs.md.

It also makes the Enhanced "2025" narration, which Enhanced and the N64 play,
from the ROM and the year clip in content/audio/ultra64. If that fails, both
play the original narration. --year-clip FILE makes a version from another
recording as build/arcade/ultra64-2025-candidate.wav, to listen to; the build
does not use it.

Run it again after changing the files; it redoes only what changed.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(ROOT / "tools"))

import build_ki2_stage_pack  # noqa: E402
import build_packs  # noqa: E402
import build_program_image  # noqa: E402
import extract_audio  # noqa: E402

ARCADE = ROOT / "build/arcade"
STAGED = ARCADE / "kinst"
DISK = ARCADE / "kinst.raw"
# The Killer Instinct 2 files, which only the KI2 stage pack needs.
KI2_STAGED = ARCADE / "kinst2"
KI2_DISK = ARCADE / "kinst2.raw"
VENV = ROOT / "build/asset-python"
VENV_PYTHON = "Scripts/python.exe" if os.name == "nt" else "bin/python3"
# The Enhanced narration made from another --year-clip, to listen to.
YEAR_CANDIDATE = ARCADE / "ultra64-2025-candidate.wav"
YEAR_CLIP = ROOT / "content/audio/ultra64/year-2025.mp3"
PROVENANCE = ROOT / "content/audio/ultra64/provenance.json"
# Reuse only complete N64 movie streams matching the active catalog.
STREAMS = ROOT / "build/n64-media/streams"
REQUIREMENTS = HERE / "requirements.txt"

BOOT_ROM = build_program_image.ROM_NAME
ROMS = {BOOT_ROM: build_program_image.ROM_SHA1, **extract_audio.ROM_SHA1}
DESCRIPTIONS = {BOOT_ROM: "the v1.5d boot ROM"} | {
    name: "a sound ROM" for name in extract_audio.ROM_SHA1
}
DISK_BYTES = 131076608
DISK_SHA1 = "a37a2c5e52ea936a715210d237874dd573bb002f"
CHD_SHA1 = "81d833236e994528d1482979261401b198d1ca53"
MIN_PYTHON = (3, 11)
FFMPEG_VERSION = "8.0"

# Build inputs that no tool makes from the ROM yet. Each is (what, path, why).
NO_TOOL = {
    "n64": (),
    "desktop": (),
}

N64_STAGES = (
    "castle factory glacius lava ruins skull statue street catwalk gym temple canyon reactor".split()
    + [f"stage{n}" for n in (6, 7, 8, 9)]
)
# The 2025 narration Enhanced plays and the N64 bundle packs, if it is there.
ULTRA64_2025 = ROOT / "assets/generated/audio/ultra64-2025.wav"

# Desktop inputs that are not in the arcade game. Without them the desktop
# build leaves out what they add. The music and announcer packs are made by
# build_packs.py, and the KI2 stage pack by build_ki2_stage_pack.py.
OPTIONAL = (
    (
        "KI2 stage pack",
        "content/packs/stages/ki2/assets/stage00/cache.bin",
        "the KI2 stages are left out. Give your MAME kinst2 folder with --ki2-rom-dir to make them",
    ),
)

# Files the N64 asset bundle reads that platform/desktop/shared/assets.mk makes.
N64_SHARED_ASSETS = tuple(
    str(ROOT / "assets/generated" / name)
    for name in (
        *(f"{stage}/cache.bin" for stage in N64_STAGES),
        *(f"stage{n}/fall.bin" for n in (6, 7, 8, 9)),
        "stage7/palette.bin",
        *(
            f"selection/{name}"
            for name in (
                "cabinet-title.bin",
                "records-attract.bin",
                "selection-art.bin",
                "selection-ui.bin",
                "selection-movies.bin",
                "attract-movies.bin",
                "victory-movies.bin",
                "ending-movies.bin",
            )
        ),
    )
)

# Files the N64 game reads that the component Makefile makes.
N64_ASSET_TARGETS = tuple(
    str(ROOT / "assets/generated" / name)
    for name in (
        "selection/selection-frames.bin",
        "selection/victory-frames.bin",
        "selection/attract-frames.bin",
        "selection/ending-frames.bin",
        "selection/ending-metadata.bin",
        "stage8/fall-cache.bin",
        "stage9/fall-cache.bin",
    )
)


class SetupError(Exception):
    pass


def sha1_file(path):
    digest = hashlib.sha1()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def chd_hashes(header):
    """Return (data SHA-1, CHD SHA-1) from a v4 or v5 CHD header, or None."""
    if header[:8] != b"MComprHD" or len(header) < 108:
        return None
    version = struct.unpack(">I", header[12:16])[0]
    if version == 5 and len(header) >= 124:
        return header[64:84].hex(), header[84:104].hex()
    if version in (3, 4):
        offset = 88 if version == 4 else 100
        return header[offset : offset + 20].hex(), header[48:68].hex()
    return None


class Source:
    """One file the user gave: a path, or a member of a .zip."""

    def __init__(self, label, path, member=None):
        self.label, self.path, self.member = label, path, member

    def read(self):
        if self.member is None:
            return self.path.read_bytes()
        with zipfile.ZipFile(self.path) as archive:
            return archive.read(self.member)


def scan(rom_dir, *, sizes=None):
    """Hash files in rom_dir and ZIPs, optionally filtering by size. Always check CHD headers.

    Returns ({sha1: Source}, {lowercase name: [(Source, sha1)]}, [CHD files]).
    """
    by_hash, by_name, chds = {}, {}, []

    def add(source, name, digest):
        by_hash.setdefault(digest, source)
        by_name.setdefault(name.lower(), []).append((source, digest))

    for path in sorted(p for p in rom_dir.rglob("*") if p.is_file()):
        label = str(path.relative_to(rom_dir))
        with open(path, "rb") as stream:
            header = stream.read(124)
        hashes = chd_hashes(header)
        if hashes:
            chds.append((path, *hashes))
            continue
        if zipfile.is_zipfile(path):
            for archive, info in build_packs.zip_members(path):
                if info.is_dir() or info.file_size > 1 << 26:
                    continue
                if sizes is not None and info.file_size not in sizes:
                    continue
                data = build_packs.read_candidate(archive, info)
                if data is None:
                    continue
                name = Path(info.filename).name
                source = Source(f"{label}:{info.filename}", path, info.filename)
                add(source, name, hashlib.sha1(data).hexdigest())
            continue
        size = path.stat().st_size
        if sizes is not None and size not in sizes:
            continue
        if size in (DISK_BYTES, build_ki2_stage_pack.DISK_BYTES) or size <= 1 << 26:
            add(Source(label, path), path.name, sha1_file(path))
    return by_hash, by_name, chds


def identify(rom_dir, *, inventory=None):
    """Match the folder against the files the game needs.

    Returns ({name: Source}, disk) where disk is ("raw", Source) or ("chd", path).
    Raises SetupError naming every problem.
    """
    by_hash, by_name, chds = inventory or scan(rom_dir)
    found, problems = {}, []
    for name, expected in ROMS.items():
        if expected in by_hash:
            found[name] = by_hash[expected]
            continue
        problem = f"Missing {name}, {DESCRIPTIONS[name]} (SHA-1 {expected})."
        if name == BOOT_ROM:
            others = [
                f"{source.label} is {build_program_image.OTHER_ROMS[digest]}"
                for digest, source in by_hash.items()
                if digest in build_program_image.OTHER_ROMS
            ]
            if others:
                problem += " Found instead: " + "; ".join(others) + ". This port needs v1.5d."
        for source, digest in by_name.get(name, []):
            problem += (
                f" {source.label} has that name but SHA-1 {digest}: it is damaged "
                "or from another version of the game."
            )
        problems.append(problem)
    disk = None
    if DISK_SHA1 in by_hash:
        disk = ("raw", by_hash[DISK_SHA1])
    else:
        for path, data_sha1, chd_sha1 in chds:
            if data_sha1 == DISK_SHA1:
                disk = ("chd", path)
                break
        if disk is None:
            problem = (
                f"Missing the hard disk: kinst.chd (CHD SHA-1 {CHD_SHA1}) or its extracted "
                f"image kinst.raw ({DISK_BYTES} bytes, SHA-1 {DISK_SHA1})."
            )
            for path, data_sha1, chd_sha1 in chds:
                problem += (
                    f" {path.name} holds a different disk (CHD SHA-1 {chd_sha1}): "
                    "another game or version."
                )
            for source, digest in by_name.get("kinst.raw", []):
                problem += f" {source.label} has SHA-1 {digest}: it is damaged or another version."
            problems.append(problem)
    if problems:
        raise SetupError("\n".join(problems))
    return found, disk


def contains_ki2(inventory):
    """Recognize a KI2 set even when its ROMs and disk are in different folders."""
    by_hash, _, chds = inventory
    ki2 = build_ki2_stage_pack
    return (
        ki2.ROMS[ki2.BOOT_ROM] in by_hash
        or ki2.DISK_SHA1 in by_hash
        or any(data == ki2.DISK_SHA1 for _, data, _ in chds)
    )


def identify_ki2(rom_dir, *, inventory=None):
    """Match a kinst2 folder against the files the KI2 stage pack needs.

    Returns ({name: Source}, disk) like identify. Raises SetupError naming every problem.
    """
    ki2 = build_ki2_stage_pack
    by_hash, by_name, chds = inventory or scan(rom_dir)
    found, problems = {}, []
    for name, expected in ki2.ROMS.items():
        if expected in by_hash:
            found[name] = by_hash[expected]
            continue
        what = "the v1.4 boot ROM" if name == ki2.BOOT_ROM else "a sound ROM"
        problem = f"Missing {name}, {what} of Killer Instinct 2 (SHA-1 {expected})."
        for source, digest in by_name.get(name, []):
            problem += (
                f" {source.label} has that name but SHA-1 {digest}: it is damaged "
                "or from another version of the game."
            )
        problems.append(problem)
    disk = None
    if ki2.DISK_SHA1 in by_hash:
        disk = ("raw", by_hash[ki2.DISK_SHA1])
    else:
        disk = next((("chd", path) for path, data, _ in chds if data == ki2.DISK_SHA1), None)
    if disk is None:
        problems.append(
            f"Missing the Killer Instinct 2 hard disk: kinst2.chd (CHD SHA-1 {ki2.CHD_SHA1}) "
            f"or its extracted image kinst2.raw ({ki2.DISK_BYTES} bytes, "
            f"SHA-1 {ki2.DISK_SHA1})."
        )
    if problems:
        raise SetupError("In --ki2-rom-dir:\n" + "\n".join(problems))
    return found, disk


def write_if_changed(path, data):
    if path.is_file() and path.read_bytes() == data:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    staged = path.with_name(f".{path.name}.tmp")
    staged.write_bytes(data)
    staged.replace(path)
    return True


def stage(found, disk, folder=STAGED, target=DISK, size=DISK_BYTES, sha1=DISK_SHA1):
    """Copy the identified files to where the build reads them."""
    for name, source in found.items():
        if write_if_changed(folder / name, source.read()):
            print(f"  {name} <- {source.label}")
    if target.is_file() and target.stat().st_size == size and sha1_file(target) == sha1:
        return
    staged = target.with_name(f".{target.name}.tmp")
    staged.unlink(missing_ok=True)
    kind, source = disk
    if kind == "raw":
        print(f"  {target.name} <- {source.label}")
        if source.member is None:
            shutil.copyfile(source.path, staged)
        else:
            staged.write_bytes(source.read())
    else:
        chdman = shutil.which("chdman")
        if chdman is None:
            raise SetupError(
                f"{source.name} must be extracted with chdman, from MAME's tools "
                "(on macOS: brew install rom-tools; on Debian or Ubuntu: apt install "
                f"mame-tools). Or extract it yourself and put {target.name} in the folder."
            )
        print(f"  {target.name} <- {source.name} (chdman extracthd)")
        subprocess.run(
            [chdman, "extracthd", "--input", str(source), "--output", str(staged)],
            check=True,
            stdout=subprocess.DEVNULL,
        )
    if sha1_file(staged) != sha1:
        staged.unlink()
        raise SetupError(f"The disk extracted from {disk[1]} does not have SHA-1 {sha1}.")
    staged.replace(target)


def python_packages():
    """Create build/asset-python with the pinned packages, once per requirements change."""
    if sys.version_info < MIN_PYTHON:
        raise SetupError(f"Python {'.'.join(map(str, MIN_PYTHON))} or newer is required.")
    if "KI_MAC_BUNDLE" in os.environ:
        bundle = Path(os.environ["KI_MAC_BUNDLE"])
        stamp = bundle / "requirements.sha256"
        if (
            Path(sys.prefix) != bundle
            or stamp.read_text().strip() != hashlib.sha256(REQUIREMENTS.read_bytes()).hexdigest()
        ):
            raise SetupError("Bundled Python or pinned package requirements do not match.")
        return Path(sys.executable)
    python = VENV / VENV_PYTHON
    stamp = VENV / "requirements.sha256"
    wanted = hashlib.sha256(REQUIREMENTS.read_bytes()).hexdigest()
    if python.is_file() and stamp.is_file() and stamp.read_text().strip() == wanted:
        return python
    print(f"Installing Python packages in {VENV.relative_to(ROOT)}")
    subprocess.run([sys.executable, "-m", "venv", str(VENV)], check=True)
    if os.name == "nt" and not python.with_name("python3.exe").exists():
        # Make recipes invoke python3, while the Windows venv supplies python.exe.
        shutil.copyfile(python, python.with_name("python3.exe"))
    subprocess.run(
        [str(python), "-m", "pip", "install", "--quiet", "--disable-pip-version-check"]
        + ["-r", str(REQUIREMENTS)],
        check=True,
    )
    stamp.write_text(wanted + "\n")
    return python


def n64_streams_ready(directory, catalog):
    rates = catalog["budget_modes"]["6.25"]["clips"]
    files = {"ending-metadata.bin": catalog["ending_metadata"]}
    for clip in catalog["clips"]:
        name = clip["id"]
        if "mpeg1" in clip:
            files[f"{name}.m1v"] = clip["mpeg1"]
        else:
            files[f"{name}.h264"] = clip["encodes"][str(rates[name])]
    for filename, expected in files.items():
        path = directory / filename
        if not path.is_file() or path.stat().st_size != expected["bytes"]:
            return False
        if hashlib.sha256(path.read_bytes()).hexdigest() != expected["sha256"]:
            return False
    return True


def check_tools(targets, *, check_ffmpeg=True):
    """Return a list of missing or unsuitable programs."""
    problems = []
    make = shutil.which("gmake") or shutil.which("make")
    if make is None:
        problems.append("GNU Make 4.3 or newer is required (on macOS: brew install make).")
    else:
        version = subprocess.run([make, "--version"], capture_output=True, text=True).stdout
        match = re.search(r"GNU Make (\d+)\.(\d+)", version)
        if not match or tuple(map(int, match.groups())) < (4, 3):
            problems.append(f"{make} is not GNU Make 4.3 or newer.")
    if targets == ("n64",) and os.environ.get("KI_NATIVE_HELPERS"):
        for name in ("dcs_streams", "render_dcs_cue"):
            if os.name == "nt":
                name += ".exe"
            if not os.access(Path(os.environ["KI_NATIVE_HELPERS"]) / name, os.X_OK):
                problems.append(f"Missing native helper {name}")
    elif shutil.which(os.environ.get("CXX", "c++")) is None:
        problems.append("A C and C++ compiler is required.")
    if check_ffmpeg:
        problems.extend(check_media_tool(shutil.which("ffmpeg")))
    if "n64" in targets:
        sdk = Path(os.environ.get("N64_SDK_ROOT", Path.home() / ".local/share/libdragon"))
        inst = Path(os.environ.get("N64_INST", sdk / "sdk"))
        if not (inst / "include/n64.mk").is_file():
            problems.append(
                f"The N64 SDK is missing at {inst}. Run python3 tools/setup_n64.py or set "
                "N64_SDK_ROOT. See platform/n64/setup.md#local-prerequisites."
            )
    return problems


def check_media_tool(ffmpeg):
    problems = []
    if ffmpeg is None:
        problems.append(f"FFmpeg {FFMPEG_VERSION} with libx264 is required for the FMVs.")
    else:
        version = subprocess.run([ffmpeg, "-version"], capture_output=True, text=True).stdout
        if not version.startswith(f"ffmpeg version {FFMPEG_VERSION}"):
            first = version.splitlines()[0] if version else "an unknown version"
            print(
                f"note: the reference FMVs were encoded with FFmpeg {FFMPEG_VERSION}; "
                f"found {first}. The movie hash checks will say if the output differs."
            )
        encoders = subprocess.run(
            [ffmpeg, "-hide_banner", "-encoders"], capture_output=True, text=True
        ).stdout
        for codec in ("libx264", "mpeg1video"):
            if codec not in encoders:
                problems.append(f"{ffmpeg} lacks the {codec} encoder.")
    return problems


def run_make(arguments, env):
    make = shutil.which("gmake") or "make"
    if os.name == "nt":
        # MSYS Make compares targets literally against $(abspath ...).
        root = subprocess.check_output(["cygpath", "-u", ROOT], text=True).strip()
        arguments = [arg.replace(str(ROOT), root).replace("\\", "/") for arg in arguments]
        env = dict(env, ARCADE_ROM_DIR=f"{root}/{STAGED.relative_to(ROOT).as_posix()}")
    print("$", "gmake", *arguments)
    subprocess.run([make, *arguments], cwd=ROOT, env=env, check=True)


def run_python(arguments, env):
    print("$", "python3", *arguments)
    python = sys.executable if "KI_MAC_BUNDLE" in env else str(VENV / VENV_PYTHON)
    subprocess.run([python, *arguments], cwd=ROOT, env=env, check=True)


def gaps(targets):
    """Return the build inputs that are missing and that no tool makes yet."""
    missing = []
    for target in targets:
        for what, path, why in NO_TOOL[target]:
            if not (ROOT / path).exists():
                missing.append((target, what, path, why))
    return missing


def make_packs(folders, check=False, *, n64_only=False):
    """Make the optional packs whose recordings are in folders, and say what is missing."""
    shown = [str(f.relative_to(ROOT)) + "/" if f.is_relative_to(ROOT) else str(f) for f in folders]
    print("Optional packs, from " + ", ".join(shown))
    results = build_packs.build(folders, check=check, n64_only=n64_only)
    build_packs.report(results, ", ".join(shown), out=sys.stdout)
    return results


def n64_announcer_dir():
    """Follow the recording override in platform/n64/mk/playable.mk."""
    override = os.environ.get("N64_ANNOUNCER_DIR")
    if override is None and shutil.which("git"):
        override = subprocess.run(
            ["git", "-C", str(ROOT), "config", "--path", "--get", "kiport.n64AnnouncerDir"],
            capture_output=True,
            text=True,
        ).stdout.strip()
    return Path(override) if override else None


def audio_summary(results, targets):
    """Show the installed audio after the asset build's longer output."""
    print("\nOptional audio")
    for result in results:
        if "desktop" not in targets:
            continue
        label = {
            "music/ki-enhanced": "Enhanced music",
            "voices/ki-enhanced": "Desktop announcer",
        }.get(result.pack, result.pack)
        if result.status == "missing":
            status = (
                "complete pack not found" if result.total > len(result.missing) else "not found"
            )
            status += " (using arcade audio)"
        elif result.missing:
            count = result.total - len(result.missing)
            status = f"found {count} of {result.total} recordings (arcade audio for the rest)"
        else:
            status = "found"
        print(f"  {label}: {status}")
    if "n64" in targets:
        override = n64_announcer_dir()
        folder = override or ROOT / "assets/generated/audio"
        for label, name in [("Ultra", "ultra-combo.wav"), ("Combo Breaker", "combo-breaker.wav")]:
            if (folder / name).is_file():
                status = "found"
            elif override:
                status = f"not found (required in {folder})"
            else:
                status = "not found (using arcade audio)"
            print(f"  N64 KI (2013) {label}: {status}")


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    assets = os.environ.get("ASSET_DIR")
    root = Path(assets).expanduser().resolve() if assets else None
    parser.add_argument(
        "--rom-dir",
        type=Path,
        default=root or os.environ.get("ARCADE_ROM_DIR"),
        help="your MAME kinst folder (defaults to ASSET_DIR or ARCADE_ROM_DIR)",
    )
    parser.add_argument(
        "--ki2-rom-dir",
        type=Path,
        help="your MAME kinst2 folder (Killer Instinct 2 v1.4), to make the KI2 stage pack",
    )
    parser.add_argument(
        "--target",
        choices=("desktop", "n64", "all"),
        default="all",
        help="which game's assets to make (default: all)",
    )
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument(
        "--check", action="store_true", help="only check the files and the tools; make nothing"
    )
    parser.add_argument(
        "--year-clip",
        type=Path,
        default=YEAR_CLIP,
        help="another recording of the year; makes a candidate narration to listen to "
        "(default: the clip in content/audio/ultra64, which the build uses)",
    )
    for name, folder in build_packs.SOURCE_FOLDERS.items():
        parser.add_argument(
            f"--{name}-dir",
            type=Path,
            default=root or folder,
            help=f"recordings for the optional packs (default: ASSET_DIR or {folder.relative_to(ROOT)})",
        )
    args = parser.parse_args()
    n64_only = args.target == "n64"
    if not args.rom_dir:
        parser.error("Set ASSET_DIR in ~/.config/ki-port/local.toml or pass --rom-dir DIR")
    pack_folders = []
    for name, default in build_packs.SOURCE_FOLDERS.items():
        if n64_only and name == "soundtrack":
            continue
        folder = getattr(args, f"{name}_dir").expanduser().resolve()
        if folder not in pack_folders:
            pack_folders.append(folder)
        if folder != default and not folder.is_dir():
            parser.error(f"not a folder: {folder}")
    if not args.year_clip.is_file():
        parser.error(f"--year-clip must be a file: {args.year_clip}")
    targets = ("desktop", "n64") if args.target == "all" else (args.target,)
    rom_dir = args.rom_dir.expanduser().resolve()
    if not rom_dir.is_dir():
        parser.error(f"--rom-dir must be a folder: {rom_dir}")
    ki2_dir = args.ki2_rom_dir and args.ki2_rom_dir.expanduser().resolve()
    if ki2_dir and not ki2_dir.is_dir():
        parser.error(f"--ki2-rom-dir must be a folder: {ki2_dir}")
    try:
        print(f"Checking {rom_dir}")
        inventory = scan(rom_dir)
        found, disk = identify(rom_dir, inventory=inventory)
        print(f"  found all {len(found)} ROMs and the disk ({disk[0]})")
        ki2_inventory = None
        if root and not n64_only and not ki2_dir:
            sources = inventory if root == rom_dir else scan(root)
            if contains_ki2(sources):
                ki2_dir = root
                ki2_inventory = sources
            elif (root / "ki2").is_dir() and any(
                p.is_file() and not p.name.startswith(".") for p in (root / "ki2").rglob("*")
            ):
                ki2_dir = root / "ki2"
        if ki2_dir:
            print(f"Checking KI2 inputs in {ki2_dir}")
            ki2_found, ki2_disk = identify_ki2(ki2_dir, inventory=ki2_inventory)
            print(f"  found all {len(ki2_found)} KI2 ROMs and the disk ({ki2_disk[0]})")
        problems = check_tools(targets)
        if problems:
            raise SetupError("\n".join(problems))
        if args.check:
            make_packs(pack_folders, check=True, n64_only=n64_only)
            for target, what, path, why in gaps(targets):
                print(f"not yet buildable ({target}): {what}, {path}: {why}")
            return
        stage(found, disk)
        if ki2_dir:
            ki2 = build_ki2_stage_pack
            stage(ki2_found, ki2_disk, KI2_STAGED, KI2_DISK, ki2.DISK_BYTES, ki2.DISK_SHA1)
        python = python_packages()
    except SetupError as error:
        sys.exit(f"setup: {error}")
    unbuilt = []
    try:
        # Explicit Builder selections are already decoded into the chosen slots.
        # Do not rediscover or overwrite them by matching the other slot's audio.
        if n64_only and os.environ.get("KI_BUILDER_VOICES") == "1":
            audio_packs = []
        else:
            audio_packs = make_packs(pack_folders, n64_only=n64_only)
    except build_packs.PackError as error:
        audio_packs = None
        unbuilt.append(f"optional packs: {error}")
    env = dict(os.environ)
    env["PATH"] = f"{python.parent}{os.pathsep}{env['PATH']}"
    env["ARCADE_ROM_DIR"] = str(STAGED)
    disk_arg = f"ARCADE_DISK={DISK}"
    run_make([f"-j{args.jobs}", "arcade-program", "arcade-ram", disk_arg], env)
    if n64_only and os.environ.get("KI_BUILDER_YEAR") == "original":
        # The narration rule normally extracts all eight sound ROMs as a prerequisite.
        print("Keeping the original 1995 Ultra 64 narration.")
        run_make(
            [
                "-f",
                "platform/desktop/shared/assets.mk",
                str(ROOT / "assets/generated/audio/u10-l1"),
                disk_arg,
            ],
            env,
        )
    else:
        approved = json.loads(PROVENANCE.read_text())["runtime_sha256"]
        if (
            ULTRA64_2025.exists()
            and hashlib.sha256(ULTRA64_2025.read_bytes()).hexdigest() != approved
        ):
            print(
                f"Replacing {ULTRA64_2025.relative_to(ROOT)}, which is not the approved narration."
            )
            ULTRA64_2025.unlink()
        try:
            run_make(["-f", "platform/desktop/shared/assets.mk", "ultra64-2025", disk_arg], env)
        except subprocess.CalledProcessError:
            unbuilt.append(
                f"Enhanced 2025 narration, {ULTRA64_2025.relative_to(ROOT)}: make_ultra64_2025.py "
                "failed; see its message above. Enhanced and the N64 play the original narration"
            )
    if "desktop" in targets:
        run_make([f"-j{args.jobs}", "desktop-assets", disk_arg], env)
        if ki2_dir and not build_ki2_stage_pack.installed():
            try:
                run_python(
                    [str(HERE / "build_ki2_stage_pack.py"), "--rom-dir", str(KI2_STAGED)]
                    + ["--disk", str(KI2_DISK)],
                    env,
                )
            except subprocess.CalledProcessError:
                unbuilt.append(
                    "KI2 stage pack, content/packs/stages/ki2/assets: build_ki2_stage_pack.py "
                    "failed; see its message above"
                )
        for what, path, effect in OPTIONAL:
            if not (ROOT / path).exists():
                print(f"Not installed: {what} ({path}); {effect}.")
    if "n64" in targets:
        if "desktop" not in targets:
            run_make(
                [f"-j{args.jobs}", "-f", "platform/desktop/shared/assets.mk"]
                + [*N64_SHARED_ASSETS, disk_arg],
                env,
            )
        run_make(
            [f"-j{args.jobs}", "-f", "platform/n64/Makefile", *N64_ASSET_TARGETS, disk_arg], env
        )
        try:
            run_make(["-f", "platform/n64/Makefile", "playable-assets", disk_arg], env)
        except subprocess.CalledProcessError:
            unbuilt.append(
                "n64: N64 asset bundle, assets/generated/n64-playable/assets.dfs: "
                "the bundle rule failed; see its message above"
            )
        catalog = ROOT / "platform/n64/tools/packaging/cart64_fmv_catalog.json"
        if not n64_streams_ready(STREAMS, json.loads(catalog.read_text())):
            frames = ROOT / "assets/generated/selection"
            run_make(["n64-cart64-fmv-media", f"N64_FMV_FRAMES={frames}"], env)
    year_clip = args.year_clip.expanduser().resolve()
    if year_clip != YEAR_CLIP.resolve():
        run_python(
            [
                str(HERE / "make_ultra64_2025.py"),
                "--year-clip",
                str(year_clip),
                "--output",
                str(YEAR_CANDIDATE),
            ],
            env,
        )
        print(f"Wrote {YEAR_CANDIDATE.relative_to(ROOT)} to listen to; the build does not use it.")
    if audio_packs is not None:
        audio_summary(audio_packs, targets)
    missing = gaps(targets)
    if missing:
        print("\nThese build inputs have no tool yet and are missing:")
        for target, what, path, why in missing:
            print(f"  {target}: {what}, {path}: {why}")
    if unbuilt:
        print("\nThese build inputs could not be made:")
        for line in unbuilt:
            print(f"  {line}")
    if missing or unbuilt:
        sys.exit(1)
    print("\nAll assets are ready. Build with gmake macos or gmake n64.")


if __name__ == "__main__":
    main()
