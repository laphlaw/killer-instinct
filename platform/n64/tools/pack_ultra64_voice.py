"""Pack the 2025 Ultra64 narration for the fixed half-rate N64 DAC.

tools/assets/make_ultra64_2025.py makes the WAV from the ROM and the year clip.
"""

import hashlib
import subprocess
import wave
from pathlib import Path

import numpy as np
from scipy.signal import resample_poly

APPROVED_SHA256 = "93e76344d669d509f6808c262487804f12ea0f88a04007d1192d7dec72b20b06"
SOURCE_NAME = "ultra64-2025.wav"
PACK_NAME = "ultra64-voice.ulaw"


def _mulaw(samples):
    magnitude = np.minimum(np.abs(samples), 32635) + 132
    exponent = np.searchsorted((256, 512, 1024, 2048, 4096, 8192, 16384), magnitude, side="right")
    mantissa = (magnitude >> (exponent + 3)) & 15
    return (255 ^ ((samples < 0) * 128 | exponent << 4 | mantissa)).astype(np.uint8)


def pack_ultra64_voice(root: Path, romfs: Path, source: Path | None = None):
    if source is None:
        relative = Path("assets/generated/audio") / SOURCE_NAME
        source = root / relative
        if not source.is_file():
            common = subprocess.check_output(
                ["git", "rev-parse", "--path-format=absolute", "--git-common-dir"],
                cwd=root,
                text=True,
            )
            source = Path(common.strip()).parent / relative
    if not source.is_file():
        raise FileNotFoundError(
            f"Make the 2025 narration with tools/assets/make_ultra64_2025.py: {source}"
        )
    if hashlib.sha256(source.read_bytes()).hexdigest() != APPROVED_SHA256:
        raise ValueError(f"Unexpected Ultra64 narration input: {source}")
    size = encode_narration(source, romfs)
    return {"source_sha256": APPROVED_SHA256, "samples": size, "rate": 15625}


def encode_narration(source, romfs):
    """Encode a complete edited line into the fixed Ultra 64 narration slot."""
    with wave.open(str(source), "rb") as audio:
        assert audio.getparams()[:4] == (1, 2, 31250, 199760)
        original = np.frombuffer(audio.readframes(199760), dtype="<i2")
    samples = np.clip(np.rint(resample_poly(original, 1, 2)), -32768, 32767).astype(np.int32)
    encoded = _mulaw(samples)
    if encoded.size != 99880:
        raise ValueError("Ultra 64 narration must encode to exactly 99,880 bytes")
    (romfs / PACK_NAME).write_bytes(encoded.tobytes())
    return int(encoded.size)
