#!/usr/bin/env python3
"""Validate a preset/music pack and print its portable, pinned routing plan.

This tool does not launch the app or enable replacement playback.
"""

import argparse
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.presentation.content import ContentError, resolve_presentation


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--content-root", type=Path, default=ROOT / "content")
    parser.add_argument("--preset", default="original")
    parser.add_argument("--music", help="independent music-pack ID; use remastered/custom preset")
    args = parser.parse_args()
    try:
        plan = resolve_presentation(args.content_root, args.preset, music=args.music)
    except ContentError as error:
        print(f"Presentation configuration error: {error}", file=sys.stderr)
        return 2
    print(json.dumps(plan, indent=2, sort_keys=True, allow_nan=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
