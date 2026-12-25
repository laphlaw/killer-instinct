#!/usr/bin/env python3
"""Pack the attract ROM's music: the retail attract theme with the 2025 line.

The input comes from render_attract_theme.cpp, linked against the Mac build's
audio objects (audio, music_track, audio_device, DCSDecoder, DCSDecoderNative):

  render <assets> theme.wav 1300 2200 1902

That starts the theme at tick 60, the Enhanced narration 1240 ticks later and
the Killer Instinct logo's cue (3360) 1842 ticks later, the original attract's
own spacing. The ROM's music starts with the copyright
card at attract tick 0, so every later beat falls where it does in the
original. Mono 16-bit big-endian PCM at the render's own 31250 Hz, the rate the game's
sound runs at, so nothing is resampled or quantised.
"""

import argparse
import wave
from pathlib import Path

import numpy as np

HZ = 58.981182643489
RATE = 31250
THEME_CUE = 60  # ticks into the render
THEME_FROM = 0  # the attract tick of the copyright card
THEME_TO = 2075  # one second past the end of the KI logo
FADE_TICKS = 120


def main():
    p = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    p.add_argument("render", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("--preview-wav", type=Path)
    a = p.parse_args()
    with wave.open(str(a.render), "rb") as w:
        assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (1, 2, RATE)
        pcm = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(np.float64)
    start, count = (
        int((THEME_CUE + THEME_FROM) * RATE / HZ),
        int((THEME_TO - THEME_FROM) * RATE / HZ),
    )
    clip = pcm[start : start + count].copy()
    assert len(clip) == count
    fade = int(FADE_TICKS * RATE / HZ)
    clip[-fade:] *= 0.5 + 0.5 * np.cos(np.pi * np.linspace(0, 1, fade))
    pcm16 = np.clip(np.rint(clip), -32768, 32767).astype(np.int32)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_bytes(pcm16.astype(">i2").tobytes())
    if a.preview_wav:
        with wave.open(str(a.preview_wav), "wb") as w:
            w.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
            w.writeframes(pcm16.astype("<i2").tobytes())
    print(f"{a.output}: {len(pcm16)} samples at {RATE} Hz ({len(pcm16) / RATE:.2f} s)")


if __name__ == "__main__":
    main()
