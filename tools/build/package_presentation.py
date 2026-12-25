#!/usr/bin/env python3
"""Package pinned presentation plans/media for the current native provider."""

import argparse
import json
from pathlib import Path
import shutil
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.presentation.content import resolve_presentation


def plan_file(bundle, preset):
    """Locate current plans or a retained pre-rename comparison bundle."""
    canonical = "remastered" if preset in ("remastered", "remix", "enhanced") else preset
    path = Path(bundle) / "plans" / f"{canonical}.json"
    legacy = Path(bundle) / "plans/remix.json"
    return legacy if canonical == "remastered" and not path.exists() and legacy.exists() else path


def package(root, destination):
    # Validate all before writing the bundle. A pack with none of its files
    # installed plays the original, and so does a music cue whose files are
    # missing; any other pack with some files missing is an error.
    plans = {
        path.stem: resolve_presentation(root, path.stem, absent_packs=True)
        for path in sorted((root / "presets").glob("*.json"))
    }
    # The game checks each plan against its preset, so a preset that fell back
    # is written to the bundle with the selections its plan uses.
    fallbacks = {}
    for name, plan in plans.items():
        preset = json.loads((root / "presets" / f"{name}.json").read_text())
        for category, selection in preset["selections"].items():
            if plan["selections"][category] != selection:
                print(
                    f"{name}: the {category} pack {selection} is not installed; using the original",
                    file=sys.stderr,
                )
                preset["selections"][category] = plan["selections"][category]
                fallbacks[name] = preset
    for plan in plans.values():
        for cue, group in plan["voices"].items():
            for route in group.get("variants", [group]):
                if route["provider"] == "replacement" and (
                    route["channels"] != 1
                    or route["sample_rate"] != 31250
                    or route["loop"] is not None
                ):
                    raise ValueError("Native voices require one-shot mono31250 PCM16")
        for cue, route in plan["music"].items():
            if route["provider"] == "replacement":
                if (
                    (
                        cue not in ("music.selection", "music.credits", "music.humiliation")
                        and not re.fullmatch(
                            r"music\.stage\.[a-z0-9]+(?:-[a-z0-9]+)*\.slot[0-3]", cue
                        )
                    )
                    or route["channels"] != 1
                    or route["sample_rate"] != 31250
                ):
                    raise ValueError(
                        "Native provider requires selection/credits/humiliation/stage cues "
                        "as mono31250 PCM16"
                    )
    for name, plan in plans.items():
        folder = destination / "plans"
        folder.mkdir(parents=True, exist_ok=True)
        (folder / f"{name}.json").write_text(json.dumps(plan, indent=2, sort_keys=True) + "\n")
        for route in plan["graphics"].values():
            target = destination / route["file"]
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(root / route["file"], target)
        for group in [*plan["music"].values(), *plan["voices"].values()]:
            for route in group.get("variants", [group]):
                if route["provider"] == "replacement":
                    target = destination / route["file"]
                    target.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(root / route["file"], target)
    for name, preset in fallbacks.items():
        target = destination / "presets" / f"{name}.json"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(json.dumps(preset, indent=2) + "\n")
    if "remastered" in plans:
        for folder in ("plans", "presets"):
            (destination / folder / "remix.json").unlink(missing_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--content-root", type=Path, default=ROOT / "content")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    package(args.content_root.resolve(), args.output.resolve())
