"""Build one commit with neutral compilers and hash what it produces.

Every build uses its own copy of the source, so any number can run at once.
"""

import hashlib
import os
from pathlib import Path
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tarfile
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import local_config

PARTS = ("game", "components", "profiles", "macos")
PROFILES = (
    "N64_BOOT_DIAGNOSTICS",
    "N64_STAGE_PROFILE",
    "N64_EFFECT_PROFILE",
    "N64_AUDIO_HANDOFF_TRACE",
    "N64_CART_USB_TRACE",
    "N64_AI_TRACE",
)
# Prepared files a checkout does not track. A local setting replaces each default.
INPUTS = {
    "N64_PLAYABLE_ASSETS": "assets/generated/n64-playable",
    "N64_FMV_STREAMS": "build/n64-media/streams",
    "N64_FMV_ATTRACT_MPEG1": "build/n64-media/attract-mpeg1",
    "N64_FMV_VERSUS_MPEG1": "build/n64-media/versus-mpeg1",
    "N64_FMV_ATTRACT_FRAMES_DIR": "assets/generated/selection",
    "N64_OPENING_MEDIA": "build/n64-media/opening",
    "OPENING_DATA": "platform/n64/assets/opening",
}
STAGE_PACK = "content/packs/stages/ki2"
GENERATED_HEADERS = [
    f"build/generated/{name}_data.h"
    for name in (
        "combat",
        "command",
        "cpu_ai",
        "records_ui",
        "attract_overlay",
        "audio",
        "attract",
        "ending",
        "victory_audio",
    )
]
# Tables made from the arcade data that the shared core includes. The N64
# component ROMs use the compact cinematics table in place of the native one.
CORE_TABLES = [
    *(
        f"core/generated/{name}.h"
        for name in (
            "fighter_data",
            "fighter_stream_data",
            "fighter_stream_native_cinematics",
            "hit_effects_data",
            "hud_data",
        )
    ),
    "platform/n64/src/policy/common/core/generated/fighter_cinematics.h",
]
# Settings from the calling shell or make that would change a build.
IGNORED_ENVIRONMENT = re.compile(
    r"MAKE.*|MFLAGS|GNUMAKEFLAGS|OUT|APP|CC|CXX|AS|LD|CCACHE|CPATH|\w*FLAGS|N64_RELEASE|"
    r"DESKTOP_RE\w+|SESSION_HOOKS|PLAYABLE_PARENT|N64_GAME_OUT|N64_FINISHER_REPLAYS|"
    + "|".join(PROFILES)
)


class BuildFailed(Exception):
    """A commit did not build."""


def git(*arguments):
    result = subprocess.run(["git", "-C", str(ROOT), *arguments], capture_output=True, text=True)
    if result.returncode:
        raise BuildFailed(f"git {' '.join(arguments)}: {result.stderr.strip()}")
    return result.stdout.strip()


def checkouts():
    """This checkout and the main one, which usually has the prepared files."""
    common = git("rev-parse", "--path-format=absolute", "--git-common-dir")
    return [ROOT, Path(common).parent]


def find_input(relative):
    return next(
        (path for path in (checkout / relative for checkout in checkouts()) if path.exists()), None
    )


def build_settings():
    """Local settings, with a checkout's prepared files for the unset inputs."""
    values = local_config.settings()
    for key, relative in INPUTS.items():
        if key not in values:
            found = find_input(relative)
            if found:
                values[key] = str(found)
    return values


def build_environment(settings):
    kept = {
        key: value for key, value in os.environ.items() if not IGNORED_ENVIRONMENT.fullmatch(key)
    }
    return {**kept, **settings}


def export_source(commit, destination):
    """Copy a commit's files. Unlike a worktree, this changes no shared Git state."""
    destination.mkdir(parents=True)
    archive = subprocess.Popen(["git", "-C", str(ROOT), "archive", commit], stdout=subprocess.PIPE)
    with tarfile.open(fileobj=archive.stdout, mode="r|") as files:
        files.extractall(destination, filter="tar")
    if archive.wait():
        raise BuildFailed(f"git archive {commit} failed")


def sha256(path):
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def hash_files(directory, pattern):
    return {path.name: sha256(path) for path in sorted(directory.glob(pattern))}


def n64_sdk(settings):
    """Find the SDK the way platform/n64/mk/sdk.mk does."""
    return Path(settings.get("N64_SDK_ROOT") or Path.home() / ".local/share/libdragon")


def n64_tool(settings, name):
    toolchain = Path(os.environ.get("N64_GCCPREFIX") or n64_sdk(settings) / "toolchain")
    return str(toolchain / f"bin/mips64-elf-{name}")


def n64_library(settings):
    return (
        Path(os.environ.get("N64_INST") or n64_sdk(settings) / "sdk") / "mips64-elf/lib/libdragon.a"
    )


def macho_sections(path):
    """Hash each section of a 64-bit Mach-O executable, without its symbol
    table, signature or build identifier."""
    data = path.read_bytes()
    magic, *_, command_count, _, _, _ = struct.unpack_from("<8I", data)
    if magic != 0xFEEDFACF:
        raise BuildFailed(f"{path.name} is not a 64-bit Mach-O file")
    sections, offset = {}, 32
    for _ in range(command_count):
        command, size = struct.unpack_from("<2I", data, offset)
        if command == 0x19:  # LC_SEGMENT_64
            count = struct.unpack_from("<I", data, offset + 64)[0]
            for index in range(count):
                fields = struct.unpack_from("<16s16s2Q5I", data, offset + 72 + index * 80)
                name, segment, address, length, start, *_, flags = fields
                key = b",".join(part.rstrip(b"\0") for part in (segment, name)).decode()
                # Zero-filled sections have a size but no contents.
                empty = flags & 0xFF in (1, 12, 18)
                contents = b"" if empty else data[start : start + length]
                sections[key] = hashlib.sha256(
                    struct.pack("<2Q", address, length) + contents
                ).hexdigest()
        offset += size
    return sections


def failure_excerpt(log):
    """Return the lines of a build log that explain why it stopped."""
    lines = re.sub(r"\x1b\[[0-9;]*[mK]", "", log).splitlines()
    errors = [line for line in lines if re.search(r"error:|undefined reference", line)]
    stop = next((index for index, line in enumerate(lines) if "***" in line), len(lines))
    return "\n".join([*errors[:8], *lines[max(0, stop - 8) : stop + 1]])


class Builder:
    """Builds the parts of one commit inside a private directory."""

    def __init__(self, commit, work, jobs, renames, keep):
        self.source, self.work = work / "source", work
        self.jobs, self.renames, self.keep = jobs, renames, keep
        self.settings = build_settings()
        self.environment = build_environment(self.settings)
        self.make_program = os.environ.get("GMAKE") or shutil.which("gmake") or "make"
        export_source(commit, self.source)
        self.tracked_headers = self.core_headers()
        self.generate_headers()

    def core_headers(self):
        return hash_files(self.source / "core/generated", "*")

    def generate_headers(self):
        """Extract the headers that every part includes."""
        for directory in ("assets/generated", "build/generated"):
            (self.source / directory).mkdir(parents=True, exist_ok=True)
        self.make(
            "headers",
            "-f",
            "platform/desktop/shared/assets.mk",
            *(str(self.source / header) for header in GENERATED_HEADERS + CORE_TABLES),
        )

    def run(self, log, *command):
        """Run a command, or report the useful part of its log."""
        path = self.work / f"{log}.log"
        with path.open("ab") as output:
            result = subprocess.run(
                command,
                cwd=self.source,
                env=self.environment,
                stdout=output,
                stderr=subprocess.STDOUT,
            )
        if result.returncode:
            raise BuildFailed(f"{log} failed:\n{failure_excerpt(path.read_text(errors='replace'))}")

    def make(self, log, *arguments):
        self.run(log, self.make_program, f"-j{self.jobs}", *arguments)

    def compiler(self, real):
        wrapper = [
            sys.executable,
            str(HERE / "neutral_cc.py"),
            *(["--renames"] if self.renames else []),
        ]
        return f"{shlex.join(wrapper)} {real}"

    def n64_compilers(self):
        return [
            f"N64_CC={self.compiler('$(N64_GCCPREFIX_TRIPLET)gcc')}",
            f"N64_CXX={self.compiler('$(N64_GCCPREFIX_TRIPLET)g++')}",
        ]

    def output(self, name):
        path = self.work / name
        path.mkdir()
        return path

    def discard(self, path):
        if not self.keep:
            shutil.rmtree(path)

    def strip(self, pattern, out, *command):
        """Hash copies of some files after a tool has removed part of each."""
        stripped = out / "stripped"
        stripped.mkdir(exist_ok=True)
        for path in sorted(out.glob(pattern)):
            self.run(
                "strip",
                n64_tool(self.settings, command[0]),
                *command[1:],
                str(path),
                "-o",
                str(stripped / path.name),
            )
        return hash_files(stripped, pattern)

    def n64_objects(self, out):
        return self.strip("*.o", out, "strip", "--strip-debug", "--remove-section=.comment")

    def build_game(self, name, *settings):
        out = self.output(name)
        self.make(name, "n64", f"N64_GAME_OUT={out}", *self.n64_compilers(), *settings)
        artifacts = {
            file: sha256(out / file)
            for file in ("Killer-Instinct.z64", "Killer-Instinct.elf.stripped")
        }
        objects = self.n64_objects(out)
        self.discard(out)
        return {"artifacts": artifacts, "objects": objects}

    def game(self):
        return self.build_game("game")

    def profiles(self):
        result = {"artifacts": {}, "objects": {}}
        for profile in PROFILES:
            built = self.build_game(profile, f"{profile}=1")
            for kind, files in built.items():
                result[kind].update({f"{profile}/{name}": value for name, value in files.items()})
        return result

    def component_names(self, arguments):
        """Ask make which component ELFs this commit defines."""
        database = subprocess.run(
            [self.make_program, "-pRrq", *arguments],
            cwd=self.source,
            env=self.environment,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
        ).stdout.decode(errors="replace")
        return sorted(set(re.findall(r"^(?:\./)?(ki-[\w-]+\.elf):", database, re.M)))

    def components(self):
        out = self.output("components")
        arguments = [
            "-C",
            str(out),
            "-f",
            str(self.source / "platform/n64/diagnostics.mk"),
            "-f",
            str(HERE / "components.mk"),
            f"OUT={out}",
            *self.n64_compilers(),
        ]
        names = self.component_names(arguments)
        if not names:
            raise BuildFailed("make lists no component ELFs")
        self.make("components", *arguments, *names)
        artifacts = self.strip("ki-*.elf", out, "strip", "--strip-all")
        objects = self.n64_objects(out)
        self.discard(out)
        return {"artifacts": artifacts, "objects": objects}

    def stage_catalog(self):
        """Generate the stage pack header, which only desktop builds include."""
        assets = find_input(f"{STAGE_PACK}/assets")
        if not assets:
            raise BuildFailed(
                f"macos needs the prepared {STAGE_PACK}/assets in this or the main checkout"
            )
        target = self.source / STAGE_PACK / "assets"
        if not target.exists():
            shutil.copytree(assets, target)
        # Commits before the tools were grouped keep the packager directly in tools/.
        packager = next(
            name
            for name in ("tools/build/package_stage_pack.py", "tools/package_stage_pack.py")
            if (self.source / name).exists()
        )
        self.run(
            "macos",
            sys.executable,
            packager,
            "--catalog",
            "build/generated/ki2_stage_pack.h",
        )

    def macos(self):
        self.stage_catalog()
        out = self.output("macos")
        program = out / "Killer-Instinct.app/Contents/MacOS/killer-instinct"
        self.make(
            "macos",
            "-f",
            "platform/desktop/macos/Makefile",
            f"OUT={out}",
            f"DESKTOP_RESOURCES={out}",
            f"CC={self.compiler('xcrun clang')}",
            str(program),
        )
        objects = hash_files(out, "*.o")
        # An object names its symbols. The linked sections do not.
        artifacts = macho_sections(program) if self.renames else objects
        self.discard(out)
        return {"artifacts": artifacts, "objects": objects if self.renames else {}}

    def build(self, part):
        start = time.monotonic()
        result = getattr(self, part)()
        # A fresh build regenerates the tracked headers, which would hide an edit.
        if not self.tracked_headers.items() <= self.core_headers().items():
            raise BuildFailed(
                "The build changed core/generated, so its generators and headers disagree"
            )
        return result, time.monotonic() - start
