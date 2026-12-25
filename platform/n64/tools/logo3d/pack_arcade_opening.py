#!/usr/bin/env python3
"""Pack the N64 opening FMV and its slowed, faded voice (private build data).

opening-83.h264     the original scene 83 pictures up to the voice's fade,
                    encoded with the game's H.264 settings, within --budget
opening-voice.ulaw  the finished "in 1995" voice, packed like the other
                    narration: 15625 Hz mono mu-law, a whole number of pairs
"""

import argparse
import importlib.util
import subprocess
import sys
from pathlib import Path

import numpy as np
from scipy.signal import resample_poly

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "packaging"))
from cart64_fmv import libdragon_slice_hint  # noqa: E402
from logo_frames import read_scene  # noqa: E402

SCENE = 4  # the attract index of scene 83
PICTURES = 72  # the pictures shown before the voice has faded


def opening_mulaw():
    path = HERE.parent / "pack_ultra64_voice.py"
    spec = importlib.util.spec_from_file_location("pack_ultra64_voice", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module._mulaw


def encode(frames, crf):
    command = [
        "ffmpeg",
        "-nostdin",
        "-v",
        "error",
        "-f",
        "rawvideo",
        "-pixel_format",
        "rgb24",
        "-video_size",
        "320x240",
        "-framerate",
        "15",
        "-i",
        "pipe:0",
        "-an",
        "-vf",
        "scale=out_color_matrix=bt709:out_range=full,format=yuv420p",
        "-c:v",
        "libx264",
        "-threads",
        "1",
        "-profile:v",
        "main",
        "-preset",
        "slow",
        "-crf",
        f"{crf:.1f}",
        "-bf",
        "0",
        "-refs",
        "2",
        "-g",
        "24",
        "-keyint_min",
        "24",
        "-sc_threshold",
        "0",
        "-x264-params",
        "no-deblock=1:no-info=1:slices=1:weightp=1:cabac=0:8x8dct=0",
        "-color_range",
        "pc",
        "-colorspace",
        "bt709",
        "-f",
        "h264",
        "pipe:1",
    ]
    return libdragon_slice_hint(
        subprocess.run(command, input=frames.tobytes(), stdout=subprocess.PIPE, check=True).stdout
    )


def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("--frames", type=Path, required=True, help="attract-frames.bin")
    ap.add_argument(
        "--voice-pcm", type=Path, required=True, help="31250 Hz 16-bit big-endian finished voice"
    )
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--budget", type=int, default=172000)
    a = ap.parse_args()
    a.output.mkdir(parents=True, exist_ok=True)
    frames = read_scene(a.frames, SCENE)[:PICTURES]
    assert len(frames) == PICTURES
    crf, video = 16.0, b""
    while True:  # the best quality inside the budget
        video = encode(frames, crf)
        if len(video) <= a.budget:
            break
        crf += 0.5
    (a.output / "opening-83.h264").write_bytes(video)
    voice = np.frombuffer(a.voice_pcm.read_bytes(), dtype=">i2").astype(np.float64)
    half = np.clip(np.rint(resample_poly(voice, 1, 2)), -32768, 32767).astype(np.int32)
    half = half[: len(half) & ~1]
    encoded = opening_mulaw()(half)
    (a.output / "opening-voice.ulaw").write_bytes(encoded.tobytes())
    print(
        f"opening-83.h264: {len(video)} bytes at CRF {crf:.1f}; opening-voice.ulaw: {len(encoded)} bytes "
        f"({len(encoded) / 15625:.2f} s)"
    )


if __name__ == "__main__":
    main()
