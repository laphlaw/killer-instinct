"""Validate explicit N64 audio selections independently of pack discovery."""

import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import wave

ROOT = Path(sys._MEIPASS) if getattr(sys, "frozen", False) else Path(__file__).resolve().parents[2]
MANIFEST = ROOT / "content/packs/voices/ki-enhanced/sources.json"
SLOTS = {"ultra-combo": "Ultra Combo", "combo-breaker": "Combo Breaker"}
MUSIC = {"alt-select": "Character Select", "alt-credits": "Credits"}
AUDIO_SLOTS = {**SLOTS, **MUSIC}
RATE = 31250
MUSIC_LIMITS = {"alt-select": 32, "alt-credits": 83}
SELECT_LOOP = 999824
OVERLAP = RATE // 50  # 20 ms
MUSIC_FILE_LIMIT = 32 * 1024 * 1024
# Only these exact edits have approved cut points. Custom tracks must fit as supplied.
MUSIC_HASHES = {
    "alt-select": "7d3f24065503abfb2df3de175f78b063e100be277395d4b5a11d269e9410d59d",
    "alt-credits": "b41d6c78617c76ede9297e8e37ca74c97bee76f15d61173c2e133d5bc5ed0480",
}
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
    limit = MUSIC_LIMITS[slot] * RATE if slot in MUSIC else REFERENCES[slot]["frames"]
    if frames <= 0:
        raise ValueError(f"{AUDIO_SLOTS[slot]} contains no audio.")
    if slot in MUSIC and frames < RATE:
        raise ValueError(f"{MUSIC[slot]} must be at least one second long.")
    if frames > limit:
        raise ValueError(
            f"{AUDIO_SLOTS[slot]} is too long. Choose a clip up to {limit / RATE:.2f} seconds."
        )


def expected_hash(slot):
    return MUSIC_HASHES[slot] if slot in MUSIC else REFERENCES[slot]["source"]["sha256"]


def check_file_size(slot, path):
    if slot in MUSIC and path.stat().st_size > MUSIC_FILE_LIMIT:
        raise ValueError(f"{MUSIC[slot]} exceeds the 32 MiB input limit.")


def inspect_clip(slot, path):
    check_file_size(slot, path)
    # Give immediate feedback for PCM WAVs without requiring FFmpeg on the host.
    # Docker checks the actual decoded samples for every format.
    try:
        with wave.open(str(path)) as audio:
            if audio.getframerate() <= 0:
                raise ValueError(f"{AUDIO_SLOTS[slot]} has an invalid sample rate.")
            check_length(slot, round(audio.getnframes() * RATE / audio.getframerate()))
    except (wave.Error, EOFError):
        pass
    return digest(path)


def stage(folder, clips):
    for slot, (path, approved_hash) in clips.items():
        check_file_size(slot, path)
        target = folder / slot
        folder.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, target)
        if digest(target) != approved_hash:
            raise ValueError(f"{AUDIO_SLOTS[slot]} changed after selection. Choose the file again.")


def convert(slot, path, output):
    # Bound decoding just beyond the limit so lengthy recordings are rejected,
    # never silently cut to fit. Only read the selected file through stdin.
    limit = MUSIC_LIMITS[slot] * RATE if slot in MUSIC else REFERENCES[slot]["frames"]
    check_file_size(slot, path)
    filters = []
    decode_limit = limit
    if slot in MUSIC and digest(path) == expected_hash(slot):
        if slot == "alt-select":
            # The recording repeats after 999824 samples at 31250 Hz. Overlap
            # 20 ms of the second pass with the beginning to smooth the seam.
            decode_limit = SELECT_LOOP + OVERLAP
            filters = ["-af", f"aresample={RATE},atrim=end_sample={decode_limit}"]
        else:
            filters = ["-af", "atrim=end=83,afade=t=out:st=80:d=2.4"]
    with path.open("rb") as source:
        result = subprocess.run(
            [
                "ffmpeg",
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
                "-ac",
                "1",
                "-ar",
                str(RATE),
                *filters,
                "-fs",
                str(2 * (decode_limit + 1)),
                "-f",
                "s16le",
                "pipe:1",
            ],
            stdin=source,
            capture_output=True,
            timeout=30,
        )
    if result.returncode:
        raise ValueError(
            f"Cannot decode {AUDIO_SLOTS[slot]}. Choose a valid WAV, FLAC, AIFF, MP3 or Ogg file."
        )
    pcm = result.stdout
    if slot == "alt-select" and filters:
        from array import array

        samples = array("h", pcm)
        if sys.byteorder != "little":
            samples.byteswap()
        if len(samples) != decode_limit:
            raise ValueError("Character Select loop could not be decoded.")
        last = OVERLAP - 1
        for i in range(OVERLAP):
            samples[i] = round((samples[SELECT_LOOP + i] * (last - i) + samples[i] * i) / last)
        if sys.byteorder != "little":
            samples.byteswap()
        pcm = samples[:SELECT_LOOP].tobytes()
    check_length(slot, len(pcm) // 2)
    # The packer stores 505 samples per 256-byte IMA block at half the PCM rate.
    # It also checks the actual encoded payload before writing the cartridge.
    if slot not in MUSIC and (len(pcm) // 2 + 1) // 2 > 505 * 128:
        raise ValueError(f"{AUDIO_SLOTS[slot]} exceeds the 32 KiB cartridge limit.")
    output.mkdir(parents=True, exist_ok=True)
    with wave.open(str(output / f"{slot}.wav"), "wb") as audio:
        audio.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        audio.writeframes(pcm)


if __name__ == "__main__":
    selected = ROOT / "sources/selected-voices"
    if not any((selected / name).is_file() for name in AUDIO_SLOTS):
        sys.exit(f"{ERROR_PREFIX}Selected clips are missing. Choose them again.")
    for slot in AUDIO_SLOTS:
        path = selected / slot
        if path.is_file():
            try:
                convert(slot, path, ROOT / "assets/generated/audio")
            except (ValueError, OSError, subprocess.SubprocessError) as exc:
                sys.exit(f"{ERROR_PREFIX}{exc}")
