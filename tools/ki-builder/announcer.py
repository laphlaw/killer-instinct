"""Validate explicit N64 voice selections independently of pack discovery."""

import hashlib
import json
import shutil
import subprocess
import sys
import wave
from pathlib import Path

ROOT = Path(sys._MEIPASS) if getattr(sys, "frozen", False) else Path(__file__).resolve().parents[2]
MANIFEST = ROOT / "content/packs/voices/ki-enhanced/sources.json"
SLOTS = {"ultra-combo": "Ultra Combo", "combo-breaker": "Combo Breaker"}
RATE = 31250
ERROR_PREFIX = "Announcer error: "


def references():
    manifest = json.loads(MANIFEST.read_text())
    files = {entry["file"]: entry for entry in manifest["files"]}
    return {Path(item["to"]).stem: files[item["file"]] for item in manifest["copies"]}


REFERENCES = references()


def digest(path):
    value = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            value.update(block)
    return value.hexdigest()


def check_length(slot, frames):
    limit = REFERENCES[slot]["frames"]
    if frames <= 0:
        raise ValueError(f"{SLOTS[slot]} contains no audio.")
    if frames > limit:
        raise ValueError(
            f"{SLOTS[slot]} is too long. Choose a clip up to {limit / RATE:.2f} seconds."
        )


def inspect_clip(slot, path):
    # Give immediate feedback for PCM WAVs without requiring FFmpeg on the host.
    # Docker checks the actual decoded samples for every format.
    try:
        with wave.open(str(path)) as audio:
            if audio.getframerate() <= 0:
                raise ValueError(f"{SLOTS[slot]} has an invalid sample rate.")
            check_length(slot, round(audio.getnframes() * RATE / audio.getframerate()))
    except (wave.Error, EOFError):
        pass
    return digest(path)


def stage(folder, clips):
    for slot, (path, approved_hash) in clips.items():
        target = folder / slot
        folder.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, target)
        if digest(target) != approved_hash:
            raise ValueError(f"{SLOTS[slot]} changed after selection. Choose the file again.")


def convert(slot, path, output, *, portable=False, env=None):
    # Bound decoding just beyond the limit so lengthy recordings are rejected,
    # never silently cut to fit. Only read the selected file through stdin.
    limit = REFERENCES[slot]["frames"]
    # Even with SIMD disabled, float resampling rounds differently on ARM
    # and x86. Specify the computation format as well as the PCM output.
    filters = ["-af", f"aresample={RATE}:tsf=dblp:ochl=mono:osf=s16"] if portable else []
    with path.open("rb") as source:
        result = subprocess.run(
            [
                "ffmpeg",
                *(["-cpuflags", "0"] if portable else []),
                "-v",
                "error",
                "-xerror",
                "-protocol_whitelist",
                "pipe",
                "-format_whitelist",
                "wav,aiff,flac,mp3,ogg",
                "-i",
                "pipe:0",
                "-map",
                "0:a:0",
                *filters,
                "-ac",
                "1",
                "-ar",
                str(RATE),
                "-fs",
                str(2 * (limit + 1)),
                "-f",
                "s16le",
                "pipe:1",
            ],
            stdin=source,
            check=False,
            env=env,
            capture_output=True,
            timeout=30,
        )
    if result.returncode:
        raise ValueError(
            f"Cannot decode {SLOTS[slot]}. Choose a valid WAV, FLAC, AIFF, MP3 or Ogg file."
        )
    pcm = result.stdout
    check_length(slot, len(pcm) // 2)
    # The packer stores 505 samples per 256-byte IMA block at half the PCM rate.
    # It also checks the actual encoded payload before writing the cartridge.
    if (len(pcm) // 2 + 1) // 2 > 505 * 128:
        raise ValueError(f"{SLOTS[slot]} exceeds the 32 KiB cartridge limit.")
    output.mkdir(parents=True, exist_ok=True)
    with wave.open(str(output / f"{slot}.wav"), "wb") as audio:
        audio.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        audio.writeframes(pcm)


if __name__ == "__main__":
    selected = ROOT / "sources/selected-voices"
    if not any((selected / name).is_file() for name in SLOTS):
        sys.exit(f"{ERROR_PREFIX}Selected clips are missing. Choose them again.")
    for slot in SLOTS:
        path = selected / slot
        if path.is_file():
            try:
                convert(slot, path, ROOT / "assets/generated/audio")
            except (ValueError, OSError, subprocess.SubprocessError) as exc:
                sys.exit(f"{ERROR_PREFIX}{exc}")
