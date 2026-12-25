#!/usr/bin/env python3
"""Copy retained private N64 inputs into this checkout; never extract/write upstream."""

import argparse, hashlib, json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
FILES = [
    *(
        "assets/generated/selection/" + p
        for p in (
            "selection-art.bin",
            "selection-ui.bin",
            "selection-movies.bin",
            "victory-movies.bin",
        )
    ),
    *(
        "assets/generated/" + p
        for p in (
            "fighter-stream.bin",
            "fighter-effects.bin",
            "hit-effects.bin",
            "hud.bin",
            "combo.bin",
            "glacius/cache.bin",
            "gym/cache.bin",
            "catwalk/cache.bin",
            "temple/cache.bin",
            "factory/cache.bin",
            "lava/cache.bin",
            "castle/cache.bin",
            "statue/cache.bin",
            "ruins/cache.bin",
            "skull/cache.bin",
            "street/cache.bin",
            "reactor/cache.bin",
            "canyon/cache.bin",
            "stage8/cache.bin",
            "stage8/fall.bin",
            "stage7/palette.bin",
            "stage9/cache.bin",
            "stage9/fall.bin",
            "stage6/cache.bin",
            "stage6/fall.bin",
        )
    ),
    *(
        "build/generated/" + p
        for p in (
            "combat_data.h",
            "command_data.h",
            "cpu_ai_data.h",
            "audio_data.h",
            "records_ui_data.h",
            "ending_data.h",
            "attract_data.h",
            "victory_audio_data.h",
        )
    ),
    *("assets/generated/audio/u" + str(chip) + "-l1" for chip in (10, 11, 12, 13, 33, 34, 35, 36)),
]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument(
        "--chicago-rooftop",
        action="store_true",
        help="Also copy original stage7 inputs for the separate opt-in Chicago Rooftop lab",
    )
    args = parser.parse_args()
    source = args.source.resolve()
    assert source != ROOT, "Source and destination must differ"
    files = FILES + (
        ["assets/generated/stage7/cache.bin", "assets/generated/stage7/fall.bin"]
        if args.chicago_rooftop
        else []
    )
    missing = [p for p in files if not (source / p).is_file()]
    if missing:
        parser.error("Missing retained inputs: " + ", ".join(missing))
    rows = []
    for name in files:
        src = source / name
        before = src.stat()
        data = src.read_bytes()
        after = src.stat()
        assert (before.st_size, before.st_mtime_ns) == (after.st_size, after.st_mtime_ns), (
            f"Input changed during copy: {src}"
        )
        dest = ROOT / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        if not dest.exists() or dest.read_bytes() != data:
            temp = dest.with_suffix(dest.suffix + ".n64-copy")
            temp.write_bytes(data)
            temp.replace(dest)
        rows.append({"path": name, "bytes": len(data), "sha256": sha(data)})
    out = ROOT / "build/n64"
    out.mkdir(parents=True, exist_ok=True)
    report = {
        "source": str(source),
        "destination": str(ROOT),
        "scope": "Local copies of existing private inputs; no asset extraction or upstream writes",
        "files": rows,
    }
    (out / "asset-inputs.json").write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            {
                "copied_or_verified": len(rows),
                "bytes": sum(r["bytes"] for r in rows),
                "receipt": str(out / "asset-inputs.json"),
            }
        )
    )


if __name__ == "__main__":
    main()
