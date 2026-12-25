#!/usr/bin/env python3
"""Import one character-select recording into a private, versioned music pack.

Requires ffmpeg for import only. Preserves the supplied file and refuses to
overwrite an existing pack; use a new pack ID/version for another soundtrack.
"""

import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import wave

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.presentation.content import identifier, resolve_presentation


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("--pack", required=True)
    p.add_argument("--name", required=True)
    p.add_argument("--version", default="1.0.0")
    p.add_argument("--gain-db", type=float, default=-9)
    p.add_argument("--content-root", type=Path, default=ROOT / "content")
    a = p.parse_args()
    identifier(a.pack, "music pack")
    if a.pack == "original" or not re.fullmatch(r"\d+\.\d+\.\d+", a.version) or not a.name.strip():
        p.error("Use a nonreserved pack ID, nonempty name and major.minor.patch version")
    if not math.isfinite(a.gain_db) or not -60 <= a.gain_db <= 12:
        p.error("gain-db must be finite within -60..12")
    source = a.source.resolve()
    root = a.content_root.resolve()
    directory = root / "packs/music" / a.pack
    if not source.is_file():
        p.error("Source file does not exist")
    if directory.exists():
        p.error("Pack already exists; choose a new pack ID")
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        p.error("ffmpeg is required for this import")
    directory.parent.mkdir(parents=True, exist_ok=True)
    digest = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
    before = digest(source)
    with tempfile.TemporaryDirectory(dir=directory.parent) as temporary:
        staged = Path(temporary) / a.pack
        (staged / "audio").mkdir(parents=True)
        audio = staged / "audio/selection.wav"
        cmd = [
            ffmpeg,
            "-hide_banner",
            "-loglevel",
            "error",
            "-i",
            str(source),
            "-vn",
            "-ac",
            "1",
            "-ar",
            "31250",
            "-c:a",
            "pcm_s16le",
            str(audio),
        ]
        subprocess.run(cmd, check=True, capture_output=True)
        with wave.open(str(audio)) as w:
            frames = w.getnframes()
        if not frames:
            raise ValueError("Recording decoded to no PCM frames")
        manifest = dict(
            schema_version=1,
            id=a.pack,
            kind="music",
            version=a.version,
            name=a.name,
            tracks={
                "music.selection": dict(
                    file="audio/selection.wav",
                    loop=dict(start_frame=0, end_frame=frames),
                    gain_db=a.gain_db,
                )
            },
        )
        (staged / "pack.json").write_text(json.dumps(manifest, indent=2) + "\n")
        assert digest(source) == before, "Import changed the supplied source"
        (staged / "import.json").write_text(
            json.dumps(
                dict(
                    source=str(source),
                    source_sha256=before,
                    converted_sha256=digest(audio),
                    conversion=cmd,
                    source_preserved=True,
                ),
                indent=2,
            )
            + "\n"
        )
        # Publish into the content root only after conversion succeeds. Validate
        # through the existing resolver and roll back this newly created pack on error.
        staged.rename(directory)
        try:
            plan = resolve_presentation(root, "remix", music=a.pack)
        except Exception:
            shutil.rmtree(directory)
            raise
    print(
        json.dumps(
            dict(
                pack=a.pack,
                directory=str(directory),
                frames=frames,
                seconds=frames / 31250,
                source_preserved=True,
                plan_sha256=plan["plan_sha256"],
            )
        )
    )


if __name__ == "__main__":
    main()
