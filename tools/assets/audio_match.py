#!/usr/bin/env python3
"""Recognize an album track by how it sounds, whatever file it came in.

    python3 tools/assets/audio_match.py fingerprint [--within] TRACK
    python3 tools/assets/audio_match.py locate FINGERPRINTS.json FILE ...

A pack's fingerprints.json describes each album track it is cut from: the
loudness of twelve frequency bands five times a second, and the onsets of a
six-second stretch 500 times a second. Neither can be played back as
music, nor can the track's overall loudness, which is also recorded. locate compares the files with every track there and prints, as JSON,
which file holds each track and how many seconds later it starts in that file
than in the reference, to within about 2 ms. MP3, AAC, FLAC and
other rips of the same recording match; a remix or another track does not.

A rip is compared with a track only when they last about as long. A
fingerprint made with --within describes part of a longer album track, such as
a cut someone made from it: it is also looked for anywhere in a longer rip,
and the offset says where the part starts in that rip.

build_packs.py runs this with the Python that setup.py installs, which has
NumPy.
"""

import argparse
import base64
import json
from pathlib import Path
import subprocess
import sys

import numpy as np

RATE = 12000
COARSE_HOP = 2400  # 5 frames a second
COARSE_FFT = 4096
FINE_HOP = 24  # 500 frames a second
FINE_FFT = 256
BAND_EDGES = np.geomspace(80, 5000, 13)
FINE_SECONDS = 6.0
# How far a rip may start before or after the reference, in seconds.
MAX_SHIFT = 4.0
# The lowest band-loudness score that counts as the same recording. AAC, Opus,
# FLAC, shifted and quieter copies of the album tracks scored 0.99 or more;
# other tracks of the same albums scored at most 0.70.
MIN_SCORE = 0.85
# An offset this small is the onset resolution, not a real shift: rips of the
# same master usually line up exactly, so they are cut on the same samples.
SNAP = 0.004


def decode(path):
    """Return the recording as mono float samples at RATE."""
    result = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", str(path), "-vn", "-ac", "1", "-ar", str(RATE)]
        + ["-f", "f32le", "-"],
        capture_output=True,
    )
    if result.returncode:
        return None
    return np.frombuffer(result.stdout, np.float32)


def duration(path):
    result = subprocess.run(
        ["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0"]
        + [str(path)],
        capture_output=True,
        text=True,
    )
    try:
        return float(result.stdout.strip())
    except ValueError:
        return None


def _spectra(samples, hop, size):
    if len(samples) < size:
        samples = np.pad(samples, (0, size - len(samples)))
    frames = np.lib.stride_tricks.sliding_window_view(samples, size)[::hop]
    return np.abs(np.fft.rfft(frames * np.hanning(size), axis=1))


def bands(samples, hop=COARSE_HOP):
    """Band loudness in dB, one row per hop samples."""
    spectra = _spectra(samples, hop, COARSE_FFT) ** 2
    freqs = np.fft.rfftfreq(COARSE_FFT, 1 / RATE)
    energy = np.stack(
        [
            spectra[:, (freqs >= lo) & (freqs < hi)].sum(1)
            for lo, hi in zip(BAND_EDGES, BAND_EDGES[1:])
        ],
        1,
    )
    return 10 * np.log10(energy / COARSE_FFT**2 + 1e-12)


def onsets(samples):
    """Spectral flux, one value per fine frame."""
    log = np.log1p(_spectra(samples, FINE_HOP, FINE_FFT))
    return np.r_[0, np.maximum(np.diff(log, axis=0), 0).sum(1)]


def loudness(path):
    """Integrated loudness in LUFS (EBU R128), measured by FFmpeg."""
    result = subprocess.run(
        [
            "ffmpeg",
            "-hide_banner",
            "-nostats",
            "-i",
            str(path),
            "-af",
            "ebur128",
            "-f",
            "null",
            "-",
        ],
        capture_output=True,
        text=True,
    )
    values = [
        line.split()[1] for line in result.stderr.splitlines() if line.strip().startswith("I:")
    ]
    return float(values[-1])


def _pack(values):
    return base64.b64encode(values.astype(np.uint8).tobytes()).decode()


def _unpack(text, columns=1):
    values = np.frombuffer(base64.b64decode(text), np.uint8).astype(np.float64)
    return values.reshape(-1, columns) if columns > 1 else values


def fingerprint(path, within=False):
    samples = decode(path)
    if samples is None or not len(samples):
        raise SystemExit(f"cannot decode {path}")
    seconds = len(samples) / RATE
    coarse = np.clip(np.round((bands(samples) + 120) * 2), 0, 255)
    flux = onsets(samples)
    start = round(seconds * 0.3, 2)
    first = int(start * RATE / FINE_HOP)
    window = flux[first : first + int(FINE_SECONDS * RATE / FINE_HOP)]
    fine = np.round(255 * window / max(window.max(), 1e-9))
    probe = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_entries"]
        + ["stream=sample_rate", "-of", "csv=p=0", str(path)],
        capture_output=True,
        text=True,
    )
    result = {
        "rate": int(probe.stdout.strip().split(",")[0]),
        "seconds": round(seconds, 3),
        "lufs": round(loudness(path), 2),
        "bands": _pack(coarse),
        "onsets_start": start,
        "onsets": _pack(fine),
    }
    if within:
        result["within"] = True
    return result


def _band_score(candidate, reference, lag):
    """Similarity of the band loudness when candidate frame i + lag meets reference frame i."""
    first = max(0, -lag)
    last = min(len(reference), len(candidate) - lag)
    if last - first < len(reference) // 2:
        return -1.0
    a = candidate[first + lag : last + lag]
    b = reference[first:last]
    a = a - a.mean(0)
    b = b - b.mean(0)
    return float((a * b).sum() / (np.linalg.norm(a) * np.linalg.norm(b) + 1e-9))


def compare(samples, reference):
    """Return (score, offset in seconds) of samples against one fingerprint."""
    # Compare at quarter-frame steps, so a rip shifted by half a frame still
    # lines up: reference frame i meets candidate step 4 * i + lag.
    steps = 4
    candidate = bands(samples, COARSE_HOP // steps)
    expected = _unpack(reference["bands"], len(BAND_EDGES) - 1) / 2 - 120
    reach = int(MAX_SHIFT * RATE / COARSE_HOP) * steps
    # A part of a longer track may start anywhere in it.
    last = reach
    if reference.get("within"):
        last += max(0, len(candidate) - steps * len(expected))
    score, lag = max(
        (_band_score(candidate[lag % steps :: steps], expected, lag // steps), lag)
        for lag in range(-reach, last + 1)
    )
    if score < MIN_SCORE:
        return score, None
    flux = onsets(samples)
    window = _unpack(reference["onsets"])
    per_coarse = COARSE_HOP // FINE_HOP
    centre = int(reference["onsets_start"] * RATE / FINE_HOP) + lag * per_coarse // steps
    best = None
    for at in range(max(0, centre - per_coarse // 2), centre + per_coarse // 2 + 1):
        part = flux[at : at + len(window)]
        if len(part) < len(window):
            break
        a, b = part - part.mean(), window - window.mean()
        value = float((a * b).sum() / (np.linalg.norm(a) * np.linalg.norm(b) + 1e-9))
        if best is None or value > best[0]:
            best = (value, at)
    # Similar fade-outs can score highly on band loudness alone. For references
    # with that ambiguity, require the short onset pattern to match too.
    if best is None or best[0] < reference.get("min_onset_score", -1.0):
        return score, None
    at = best[1]
    # Place the peak between frames.
    values = []
    for step in (at - 1, at, at + 1):
        part = flux[step : step + len(window)] if step >= 0 else np.zeros(0)
        if len(part) < len(window):
            values = []
            break
        values.append(float(np.dot(part - part.mean(), window - window.mean())))
    shift = 0.0
    if values and values[0] - 2 * values[1] + values[2] < 0:
        shift = 0.5 * (values[0] - values[2]) / (values[0] - 2 * values[1] + values[2])
    offset = (at + shift) * FINE_HOP / RATE - reference["onsets_start"]
    # Keep a known album cut sample-aligned just as we do a stand-alone rip.
    if abs(offset) < SNAP:
        return score, 0.0
    start = reference.get("album_offset")
    if start is not None and abs(offset - start) < SNAP:
        return score, start
    return score, round(offset, 4)


def locate(references, files):
    """Return {key: {"path", "offset", "score"}} for each reference found in files."""
    found = {}
    for path in files:
        seconds = duration(path)
        if seconds is None:
            continue
        near = {
            key: ref
            for key, ref in references.items()
            if key not in found
            and (
                abs(seconds - ref["seconds"]) <= MAX_SHIFT
                or (ref.get("within") and seconds > ref["seconds"])
            )
        }
        if not near:
            continue
        samples = decode(path)
        if samples is None:
            continue
        for key, ref in near.items():
            score, offset = compare(samples, ref)
            if offset is not None:
                found[key] = {"path": str(path), "offset": offset, "score": round(score, 4)}
    return found


def load_fingerprints(path):
    """Return {sha256: fingerprint} from a pack's fingerprints.json."""
    data = json.loads(Path(path).read_text())
    if not isinstance(data, dict) or data.get("schema_version") != 1:
        raise ValueError(f"{path}: not a fingerprints.json with schema_version 1")
    tracks = data.get("tracks")
    if not isinstance(tracks, dict):
        raise ValueError(f"{path}: has no tracks")
    return tracks


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    commands = parser.add_subparsers(dest="command", required=True)
    make = commands.add_parser("fingerprint", help="print the fingerprint of an album track")
    make.add_argument("track", type=Path)
    make.add_argument(
        "--within", action="store_true", help="the track is part of a longer album track"
    )
    find = commands.add_parser("locate", help="find the fingerprinted tracks among files")
    find.add_argument("fingerprints", type=Path)
    find.add_argument("files", type=Path, nargs="*")
    args = parser.parse_args()
    if args.command == "fingerprint":
        print(json.dumps(fingerprint(args.track, args.within)))
    else:
        try:
            references = load_fingerprints(args.fingerprints)
        except (OSError, ValueError) as error:
            parser.error(str(error))
        json.dump(locate(references, args.files), sys.stdout)
        print()


if __name__ == "__main__":
    main()
