#!/usr/bin/env python3
"""Create a private music pack with a stage's main/danger/end recordings.

The base pack (for example character selection) and all supplied files remain
unchanged. Main/danger loop; end is one-shot. Aliased stage slots share files.
"""

import argparse, hashlib, json, math, shutil, subprocess, sys, tempfile, wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.presentation.content import identifier, music_catalog, resolve_presentation


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for role in ("main", "danger", "end"):
        p.add_argument("--" + role, type=Path, required=True)
    p.add_argument("--stage", action="append", required=True)
    p.add_argument("--pack", required=True)
    p.add_argument("--name", required=True)
    p.add_argument("--base-pack", default="original")
    p.add_argument("--gain-db", type=float, default=-9)
    p.add_argument("--content-root", type=Path, default=ROOT / "content")
    a = p.parse_args()
    root = a.content_root.resolve()
    identifier(a.pack, "pack")
    identifier(a.base_pack, "base pack")
    if (
        a.pack == "original"
        or not a.name.strip()
        or not math.isfinite(a.gain_db)
        or not -60 <= a.gain_db <= 12
    ):
        p.error("Invalid pack name/gain")
    catalog = music_catalog(root)
    for stage in a.stage:
        identifier(stage, "stage")
        if f"music.stage.{stage}.slot0" not in catalog:
            p.error("Unknown stage")
    base = root / "packs/music" / a.base_pack
    resolve_presentation(root, "remix", music=a.base_pack)
    manifest = (
        json.loads((base / "pack.json").read_text())
        if a.base_pack != "original"
        else dict(schema_version=1, tracks={})
    )
    destination = root / "packs/music" / a.pack
    if destination.exists():
        p.error("Pack already exists; choose a new ID")
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        p.error("ffmpeg is required for import")
    sha = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        staged = Path(tmp) / a.pack
        staged.mkdir()
        # Copy only validated declared assets, not arbitrary files from the library.
        for track in manifest["tracks"].values():
            target = staged / track["file"]
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(base / track["file"], target)
        imports = []
        for role in ("main", "danger", "end"):
            source = getattr(a, role).resolve()
            if not source.is_file():
                p.error(f"Missing {role} recording")
            before = sha(source)
            relative = f"audio/{a.stage[0]}-{role}.wav"
            audio = staged / relative
            audio.parent.mkdir(parents=True, exist_ok=True)
            command = [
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
            subprocess.run(command, check=True, capture_output=True)
            with wave.open(str(audio)) as w:
                frames = w.getnframes()
            assert frames and sha(source) == before
            imports.append(
                dict(
                    role=role,
                    source=str(source),
                    source_sha256=before,
                    pcm_sha256=sha(audio),
                    frames=frames,
                    command=command,
                )
            )
            for stage in a.stage:
                for slot in (0,) if role == "main" else (1, 2) if role == "danger" else (3,):
                    manifest["tracks"][f"music.stage.{stage}.slot{slot}"] = dict(
                        file=relative,
                        loop=None if role == "end" else dict(start_frame=0, end_frame=frames),
                        gain_db=a.gain_db,
                    )
        manifest.update(id=a.pack, kind="music", name=a.name, version="1.0.0")
        (staged / "pack.json").write_text(json.dumps(manifest, indent=2) + "\n")
        (staged / "import.json").write_text(
            json.dumps(
                dict(
                    base_pack=a.base_pack,
                    base_manifest_sha256=sha(base / "pack.json")
                    if a.base_pack != "original"
                    else None,
                    recordings=imports,
                ),
                indent=2,
            )
            + "\n"
        )
        staged.rename(destination)
        try:
            plan = resolve_presentation(root, "remix", music=a.pack)
        except Exception:
            shutil.rmtree(destination)
            raise
    print(
        json.dumps(
            dict(
                pack=a.pack,
                tracks=len(manifest["tracks"]),
                directory=str(destination),
                plan_sha256=plan["plan_sha256"],
            )
        )
    )


if __name__ == "__main__":
    main()
