#!/usr/bin/env python3
"""Build the Enhanced "2025" Ultra 64 narration from the ROM and a year clip.

Enhanced mode replaces the arcade narration "available for your home in 1995"
(attract scene 83, source 0x88029f48, sound command 5432) with the same
narration where only the year is a supplied recording. This tool remakes that
WAV from the user's sound ROMs and the year clip in content/audio/ultra64, or
another clip given with --year-clip:

1. Render command 5432 with the port's DCS decoder at 31250 Hz and the game's
   default volume, and convert it to 44100 Hz.
2. Shape the clip as the approved take was: the EQ curve, the discrete echoes,
   a diffuse reverb tail and the level, from content/audio/ultra64/provenance.json.
3. Cut the original between the recorded cut points, with short fades, and
   place the clip the recorded 60 ms before the cut.
4. Convert back to 31250 Hz with the same SciPy resampler used in step 1.

With the clip in the repository the result is the approved narration that
Enhanced and the N64 play; provenance.json records its hash. The edit was tuned
against an earlier hand-made take (approved_master_sha256), whose copy of the
original narration came from another capture and differs from this decoder's
output by about 25 sample units RMS. --compare reports how far the result is
from a reference WAV.
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np
from scipy.signal import resample_poly

ROOT = Path(__file__).resolve().parents[2]
PROVENANCE = ROOT / "content/audio/ultra64/provenance.json"
RENDERER = Path(__file__).with_name("render_dcs_cue.cpp")
DCS = ROOT / "third_party/dcs"
OUTPUT = ROOT / "assets/generated/audio/ultra64-2025.wav"
YEAR_CLIP = ROOT / "content/audio/ultra64/year-2025.mp3"
STAGED = ROOT / "build/arcade/kinst"  # where tools/assets/setup.py copies the ROMs
SOUND_ROMS = tuple(f"u{chip}-l1" for chip in (10, 11, 12, 13, 33, 34, 35, 36))

COMMAND = 5432  # the scene 83 narration
VOLUME = 210  # the desktop game's default DCS volume
DCS_RATE = 31250
EDIT_RATE = 44100
# Measured against the approved master. Its copy of the original narration
# starts 779 decoder samples after the command, with the first 247 samples at
# 0.064 of full level, and each cut fades over 10 ms.
LEAD_SAMPLES = 779
QUIET_START = (247, 0.064)
FADE = 441
# The diffuse tail is NumPy's default generator seeded with 2025, delayed by
# 3 samples, silent for the first 18 ms and decaying at the recorded RT60.
# Its energy relative to the EQ'd clip, measured, is 0.0776; provenance.json
# records the 0.12 it had before the pre-delay and the final scaling.
REVERB_SEED = 2025
REVERB_DELAY = 3
REVERB_PREDELAY = round(0.018 * EDIT_RATE)
REVERB_ENERGY = 0.0776


def ffmpeg():
    path = shutil.which("ffmpeg")
    if path is None:
        raise SystemExit("ffmpeg is required: install FFmpeg or run tools/assets/setup.py")
    return path


def render_original(rom_dir, samples, work):
    missing = [name for name in SOUND_ROMS if not (rom_dir / name).is_file()]
    if missing:
        raise SystemExit(f"{rom_dir} lacks the sound ROMs {', '.join(missing)}")
    helpers = os.environ.get("KI_NATIVE_HELPERS")
    if helpers:
        program = Path(helpers) / "render_dcs_cue"
    else:
        compiler = os.environ.get("CXX", "c++")
        program = work / "render_dcs_cue"
        sources = [RENDERER, DCS / "DCSDecoder.cpp", DCS / "DCSDecoderNative.cpp"]
        subprocess.run(
            [compiler, "-O2", "-std=c++17", f"-I{DCS}", *map(str, sources), "-o", str(program)],
            check=True,
        )
    pcm = work / "original.pcm"
    subprocess.run(
        [str(program), str(rom_dir), str(COMMAND), str(VOLUME), str(samples), str(pcm)],
        check=True,
    )
    return np.fromfile(pcm, "<i2")


def resample(samples, source_rate, target_rate):
    """Use the same filter and rounding on every CPU."""
    pcm = resample_poly(np.asarray(samples, dtype=np.float64), target_rate, source_rate)
    return np.clip(np.rint(pcm), -32768, 32767).astype("<i2")


def decode_clip(path):
    # The supplied MP3 is already mono at the edit rate. Use the fixed-point
    # decoder to avoid CPU-dependent rounding. Custom clips may be other formats.
    decoder = ["-c:a", "mp3"] if path.suffix.lower() == ".mp3" else []
    command = [
        ffmpeg(),
        "-nostdin",
        "-v",
        "error",
        "-cpuflags",
        "0",
        *decoder,
        "-i",
        str(path),
        "-ac",
        "1",
        "-ar",
        str(EDIT_RATE),
        "-f",
        "f32le",
        "pipe:1",
    ]
    out = subprocess.run(command, stdout=subprocess.PIPE, check=True).stdout
    return np.frombuffer(out, "<f4").astype(np.float64) * 32768


def equalize(signal, hz, gain_db):
    """Apply a zero-phase EQ, interpolating the gain in dB over frequency."""
    size = len(signal) + EDIT_RATE
    spectrum = np.fft.rfft(signal, size)
    gain = np.interp(np.fft.rfftfreq(size, 1 / EDIT_RATE), hz, gain_db)
    return np.fft.irfft(spectrum * 10 ** (gain / 20), size)


def echoes(signal, delays_ms, gains):
    out = np.concatenate([signal, np.zeros(EDIT_RATE)])
    for delay, gain in zip(delays_ms, gains):
        start = round(delay * EDIT_RATE / 1000)
        out[start : start + len(signal)] += gain * signal
    return out


def diffuse(signal, rt60):
    """Return the diffuse reverb tail of signal, as long as signal plus 2 s."""
    length = 2 * EDIT_RATE
    noise = np.random.default_rng(REVERB_SEED).standard_normal(length)
    response = np.concatenate([np.zeros(REVERB_DELAY), noise[:-REVERB_DELAY]])
    response *= np.exp(-3 * np.log(10) * (np.arange(length) / EDIT_RATE) / rt60)
    response[:REVERB_PREDELAY] = 0
    response *= np.sqrt(REVERB_ENERGY / np.sum(response**2))
    size = len(signal) + length
    return np.fft.irfft(np.fft.rfft(signal, size) * np.fft.rfft(response, size), size)


def make_master(original, clip, processing, reverb=True):
    """Return the 44100 Hz edited narration as 16-bit samples."""
    total = round(processing["original_duration_seconds"] * EDIT_RATE)
    base = np.zeros(total)
    base[: min(total, len(original))] = original[:total]
    cut_start, cut_end = (round(s * EDIT_RATE) for s in processing["original_cut_seconds"])
    keep = np.ones(total)
    keep[cut_start:cut_end] = 0
    keep[cut_start : cut_start + FADE] = np.linspace(1, 0, FADE, endpoint=False)
    keep[cut_end - FADE : cut_end] = np.linspace(0, 1, FADE, endpoint=False)
    shaped = equalize(clip, processing["eq_hz"], processing["eq_gain_db"])
    year = echoes(shaped, processing["echo_delays_ms"], processing["echo_gains"])
    if reverb:
        tail = diffuse(shaped, processing["estimated_original_rt60_seconds"])
        year = np.concatenate([year, np.zeros(len(tail) - len(year))]) + tail
    year *= 10 ** ((processing["level_gain_db"] + processing["year_level_adjustment_db"]) / 20)
    start = cut_start - round(processing["shift_earlier_ms"] * EDIT_RATE / 1000)
    mixed = base * keep
    end = min(total, start + len(year))
    mixed[start:end] += year[: end - start]
    return np.clip(np.rint(mixed), -32768, 32767).astype("<i2")


def write_wav(path, samples, rate):
    path.parent.mkdir(parents=True, exist_ok=True)
    staged = path.with_name(f".{path.name}.tmp")
    with wave.open(str(staged), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(rate)
        out.writeframes(np.asarray(samples, "<i2").tobytes())
    staged.replace(path)


def read_wav(path):
    with wave.open(str(path), "rb") as audio:
        assert audio.getnchannels() == 1 and audio.getsampwidth() == 2, path
        return np.frombuffer(audio.readframes(audio.getnframes()), "<i2"), audio.getframerate()


def compare(samples, reference):
    """Describe the difference between two equal-rate sample arrays."""
    a = np.asarray(samples, np.float64)
    b = np.asarray(reference, np.float64)
    n = min(len(a), len(b))
    a, b = a[:n], b[:n]
    error = a - b
    signal = np.sqrt(np.mean(b**2))
    rms = np.sqrt(np.mean(error**2))
    return {
        "samples": [len(samples), len(reference)],
        "identical": bool(len(samples) == len(reference) and not error.any()),
        "max_abs_error": int(np.abs(error).max()),
        "rms_error": round(float(rms), 2),
        "error_db_below_signal": round(float(20 * np.log10(signal / rms)), 2) if rms else None,
        "correlation": round(float(np.corrcoef(a, b)[0, 1]), 6),
    }


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument(
        "--year-clip",
        type=Path,
        default=YEAR_CLIP,
        help="the spoken year, any format FFmpeg reads (default: the clip in the repository)",
    )
    parser.add_argument(
        "--rom-dir", type=Path, help="folder with u10-l1 .. u36-l1 (ARCADE_ROM_DIR)"
    )
    parser.add_argument("--output", type=Path, default=OUTPUT)
    parser.add_argument("--master", type=Path, help="also write the 44100 Hz edit")
    parser.add_argument("--no-reverb", action="store_true", help="leave out the diffuse tail")
    parser.add_argument("--compare", type=Path, help="report the difference from this WAV")
    parser.add_argument(
        "--compare-master", type=Path, help="report the difference from this 44100 Hz edit"
    )
    args = parser.parse_args()
    rom_dir = args.rom_dir or (
        Path(os.environ["ARCADE_ROM_DIR"]) if os.environ.get("ARCADE_ROM_DIR") else STAGED
    )
    if not rom_dir.is_dir():
        parser.error("give --rom-dir, set ARCADE_ROM_DIR or run tools/assets/setup.py")
    if not args.year_clip.is_file():
        parser.error(f"no year clip at {args.year_clip}")
    provenance = json.loads(PROVENANCE.read_text())
    processing = provenance["processing"]
    clip_sha = hashlib.sha256(args.year_clip.read_bytes()).hexdigest()
    if clip_sha != provenance["supplied_year_mp3_sha256"]:
        print(
            f"note: {args.year_clip.name} is not the clip the edit was tuned for; "
            "the cut points and placement may not fit it",
            file=sys.stderr,
        )
    total = round(processing["original_duration_seconds"] * EDIT_RATE)
    with tempfile.TemporaryDirectory() as tmp:
        dcs_samples = round(total * DCS_RATE / EDIT_RATE) + DCS_RATE // 10
        original = render_original(rom_dir.expanduser(), dcs_samples, Path(tmp))
        original = original.astype(np.float64)
        original[: QUIET_START[0]] = np.rint(original[: QUIET_START[0]] * QUIET_START[1])
        original = np.concatenate([np.zeros(LEAD_SAMPLES), original]).astype("<i2")
        original = resample(original, DCS_RATE, EDIT_RATE).astype(np.float64)
    master = make_master(original, decode_clip(args.year_clip), processing, not args.no_reverb)
    if args.master:
        write_wav(args.master, master, EDIT_RATE)
    runtime = resample(master, EDIT_RATE, DCS_RATE)
    write_wav(args.output, runtime, DCS_RATE)
    report = {
        "output": str(args.output),
        "sha256": hashlib.sha256(args.output.read_bytes()).hexdigest(),
        "approved_sha256": provenance["runtime_sha256"],
        "approved": hashlib.sha256(args.output.read_bytes()).hexdigest()
        == provenance["runtime_sha256"],
        "samples": len(runtime),
    }
    if args.compare:
        reference, rate = read_wav(args.compare)
        assert rate == DCS_RATE, args.compare
        report["compare"] = compare(runtime, reference)
    if args.compare_master:
        reference, rate = read_wav(args.compare_master)
        assert rate == EDIT_RATE, args.compare_master
        report["compare_master"] = compare(master, reference)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
