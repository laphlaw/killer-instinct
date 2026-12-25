#!/usr/bin/env python3
"""Check the runtime/native build boundary without building or changing N64."""

import argparse
import hashlib
import json
from pathlib import Path
from macos_app import app_bundle, app_executable
import re
import subprocess
import shutil

ROOT = Path(__file__).resolve().parents[2]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--output", type=Path)
p.add_argument(
    "--legacy-build-dir",
    type=Path,
    help="Dry-run a pre-refactor build folder to verify dependency migration without modifying it",
)
a = p.parse_args()
runtime = ROOT / "runtime"
game = ROOT / "platform/desktop/game"
ki2 = ROOT / "platform/desktop/ki2"
folders = (runtime, game, ki2)
source_list = (game / "sources.mk").read_text()
listed = set(re.search(r"^DESKTOP_C := (.*)$", source_list, re.M)[1].split())
assert listed == {path.stem for folder in folders for path in folder.glob("*.c")}, (
    "Desktop C source list must be explicit and complete"
)
assert "DESKTOP_PLATFORM" in source_list and "macos linux windows" in source_list
cxx = set(re.search(r"^DESKTOP_CXX := (.*)$", source_list, re.M)[1].split())
assert cxx == {path.stem for path in game.glob("*.cpp")}, (
    "Desktop C++ source list must be explicit and complete"
)
for path in (path for folder in folders for path in folder.rglob("*")):
    if not path.is_file() or path.suffix not in (".c", ".h", ".cpp", ".inc"):
        continue
    text = path.read_text()
    assert not re.search(r"\b(?:ki_mac_|KiMac)\w*", text), (
        "Mac-specific public API in portable code",
        path,
    )
    assert not re.search(
        r'#\s*(?:include|import)\s*[<"](?:Cocoa|Foundation|GameController|AudioToolbox|AppKit|CoreAudio|mach/)',
        text,
    ), ("OS dependency in portable code", path)
for path in (ROOT / "core").rglob("*"):
    if path.is_file() and path.suffix in (".c", ".h", ".inc"):
        assert not re.search(
            r'#\s*include\s*[<"][^>"\n]*(?:runtime/|platform/desktop/|ki2_)', path.read_text()
        ), (
            "Shared KI1 core depends on desktop content",
            path,
        )
n64 = (ROOT / "platform/n64/Makefile").read_text()
assert not re.search(r"platform/desktop/|content/packs/|ki2", n64, re.I), (
    "N64 must not import the desktop game or content packs"
)
# The expanded KI1 port reuses individually compiled portable KI1 codecs/UI.
# Admit only this source surface, never the desktop software stage host/audio.
allowed_ki1 = {
    "selection",
    "selection_art",
    "session",
    "records",
    "records_ui",
    "cabinet_ui",
    "practice",
    "combo_challenges",
    "movie",
    "attract",
    "ending",
    "projected_stage",
    "fall_scene",
    "layered_stage",
    "arcade_ai",
}
for buildfile in (
    ROOT / "platform/n64/Makefile",
    ROOT / "platform/n64/perf.mk",
    *sorted((ROOT / "platform/n64/mk").rglob("*.mk")),
):
    if not buildfile.exists():
        continue
    rules = buildfile.read_text()
    assert not re.search(r"platform/desktop/|content/packs/|ki2", rules, re.I), buildfile
    imports = set(re.findall(r"\$\(ROOT\)/runtime/([a-z_]+)\.(?:c|h)", rules))
    assert imports <= allowed_ki1, (
        "N64 imported desktop-only module",
        buildfile,
        imports - allowed_ki1,
    )
assert "include $(ROOT)/core/sources.mk" in n64 and "C_SOURCES := $(CORE_SOURCES)" in n64
core_sources = (ROOT / "core/sources.mk").read_text()
assert (
    "runtime/" not in core_sources
    and "platform/desktop/" not in core_sources
    and "content/packs/" not in core_sources
)
mac = (ROOT / "platform/desktop/macos/Makefile").read_text()
assets = (ROOT / "platform/desktop/shared/assets.mk").read_text()
assert (
    "include $(ROOT)/platform/desktop/game/sources.mk" in mac
    and "include $(ROOT)/platform/desktop/shared/assets.mk" in mac
)
assert "package_stage_pack.py" in assets and "package_stage_pack.py" not in mac
# Make itself enforces the opt-in, including an accidental N64 include.
for fragment in ("sources.mk", "content.mk"):
    check = subprocess.run(
        ["make", "-f", str(game / fragment), "DESKTOP_PLATFORM=n64", "-n"],
        capture_output=True,
        text=True,
    )
    assert check.returncode and "requires DESKTOP_PLATFORM" in check.stderr, (
        "Desktop build fragment did not reject N64",
        fragment,
    )
tracked = subprocess.check_output(
    ["git", "ls-files", "content/packs/stages/ki2/assets"], cwd=ROOT, text=True
)
assert not tracked.strip(), "Extracted stage payloads must stay out of Git"
pack = ROOT / "content/packs/stages/ki2/pack.json"
result = dict(
    passed=True,
    modern_c_modules=len(listed),
    modern_cxx_modules=len(cxx),
    mac_apis_absent=True,
    shared_core_modern_dependencies_absent=True,
    n64_modern_engine_and_ki2_assets_absent=True,
    n64_opt_in_rejected=True,
    extracted_payloads_untracked=True,
    stage_pack_sha256=hashlib.sha256(pack.read_bytes()).hexdigest(),
    limits=[
        "Build-boundary/source inspection; not a new N64 hardware or Linux/Windows port acceptance."
    ],
)
if a.legacy_build_dir:
    legacy = a.legacy_build_dir.resolve()
    stamp = legacy / ".core-subsystems-layout-v1"
    before = stamp.exists()
    program = app_executable(app_bundle(legacy))
    identity = hashlib.sha256(program.read_bytes()).hexdigest() if program.is_file() else None
    make = shutil.which("gmake") or "make"
    check = subprocess.run(
        [make, "-n", "-f", str(ROOT / "platform/desktop/macos/Makefile"), "OUT=" + str(legacy)],
        cwd=ROOT,
        capture_output=True,
        text=True,
    )
    assert check.returncode == 0, check.stderr
    assert stamp.exists() == before, "Dry run changed the old layout stamp"
    if identity:
        assert hashlib.sha256(program.read_bytes()).hexdigest() == identity
    result["legacy_build_plan_rebound"] = True
    result["legacy_build_directory"] = str(legacy)
    result["prior_app_unchanged"] = identity
if a.output:
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps(result))
