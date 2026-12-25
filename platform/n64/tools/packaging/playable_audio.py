"""Make the N64 bundle's prepared audio from the arcade sound ROMs.

The N64 plays some DCS streams from prepared data instead of decoding them:

- logpcm/KEY.pcm: the stream's windows before the overlap step, low-pass
  filtered, at half rate, in an 8-bit logarithmic code. audio_vadpcm.cpp mixes
  them; audio-vadpcm-bank.h lists them and audio_logpcm_table.h decodes them.
- gym-native-audio.bin: for seven Boxing Gym and Temple music streams, each
  frame's decoder state before and after the frame and the coefficients it
  adds, so the decoder can skip the frame's bit unpacking. The page directory
  is boxing_gym_native_audio_pages.h.

dcs_streams.cpp decodes the streams; this module encodes and packs them.
"""

import re
import struct
import wave

# Streams played from logpcm/, by key (chip select << 20 | ROM offset).
LOGPCM_STREAMS = """
    014d32 0360de 043956 04edac 10541e 107a8e 108fdc 10bdfc 10c46c
    11ad30 12119a 128a2a 1373aa 139b30 13a27a 13c732 14104a 15d4fc
    15dbe4 15e3ea 162f04 167ea2 16a4f6 16b506 178842 20a2ba 20e6e8
    25a33a 3053a8 30696a 308018 30d830 31f52a 324256 32d326 331a1a
    332f94 3346c2 335ccc 33bf54 361ae2 372e06 373de6 374d0e 375c04
    405700 407db8 40a314 40ac1c 4121da 4256f8 4262f8 428746 42968a
    42a020 42b0bc 42e6fa 42fb8e 431026 431b4c 438454 439da8 45b052
    46c880 46cffe 4792a0 479f66 504b64 506020 507432 50c552 50ca56
    50ce18 50d51c 50e48c 50ebbc 50ff76 51b866 5261e0 527422 5280ec
    534356 53fd22 540522 540bdc 546490 5596fc 55bce2 561206 5665f4
    56c2e0 56ca12 56d0c0 56e084 56f0c2 570028 57f1c6 57f57e 60000e
    6010a4 606e02 607e14 60a26a 60cbf8 60ec2a 6100da 6115dc 61492c
    62b560 63248a 636170 63df74 6409e2 642d00 644af8 648232 649e2c
    64adf8 67cfea 7076ac 70cbc8 7103a2 71089e 711e98 7246ea 7278f8
    72d078 735c28 7364a2 73a760 76095e 761e98 764552 769370 76aa7e
    77834e
""".split()

# The Boxing Gym and Temple music streams, in the order of the asset.
GYM_STREAMS = ("12a418", "42bb52", "53d90e", "14616e", "251204", "458dd4", "54ea5c")
GYM_FRAMES_PER_PAGE = 16
GYM_PAGE_BYTES = 8192
GYM_RECORD_BYTES = 84
# The 16 frame offsets, then 4 bytes so the records' coefficients are 8-aligned.
GYM_PAGE_HEADER = 36


def codec():
    """Return the decode table and the encoder of the symmetric logarithmic code."""
    import numpy as np

    magnitude = np.rint(32767 * np.expm1(np.arange(128) * np.log(256) / 127) / 255).astype(np.int32)
    assert magnitude[0] == 0 and magnitude[-1] == 32767 and np.all(np.diff(magnitude) > 0)
    table = np.concatenate((magnitude, -magnitude)).astype(np.int16)
    midpoint = (magnitude[:-1] + magnitude[1:]) / 2

    def encode(samples):
        values = np.asarray(samples, dtype=np.int32)
        nearest = np.searchsorted(midpoint, np.abs(values), side="left")
        return (nearest + (values < 0) * 128).astype(np.uint8)

    return table, encode


def filter_kernel():
    from scipy.signal import firwin

    return firwin(63, 0.45, window=("kaiser", 8.0))


def encode_stream(source, frames, encode, kernel):
    """Encode one stream's windows; return the payload padded to 1 KiB."""
    import numpy as np
    from scipy.signal import convolve

    with wave.open(str(source), "rb") as wav:
        assert wav.getparams()[:3] == (1, 2, 31250)
        raw = np.frombuffer(wav.readframes(wav.getnframes()), dtype="<i2")
    assert len(raw) == (frames + 1) * 256 and raw[0] == 0 and not np.any(raw[-255:])
    windows = raw[1 : frames * 256 + 1].reshape(frames, 256)
    filtered = convolve(
        np.pad(windows.astype(np.float64), ((0, 0), (31, 31)), mode="reflect"),
        kernel[None, :],
        mode="valid",
    )
    target = np.clip(np.rint(filtered[:, ::2]), -32768, 32767).astype(np.int16)
    codes = encode(target)
    assert codes.shape == (frames, 128)
    payload = codes.tobytes()
    return payload + bytes(-len(payload) % 1024)


def stream_frames(wav):
    """Return the frame count of a file written by dcs_streams windows."""
    with wave.open(str(wav), "rb") as audio:
        samples = audio.getnframes()
    assert samples % 256 == 0
    return samples // 256 - 1


def logpcm_table_header(table):
    rows = (",".join(str(int(v)) for v in table[i : i + 16]) for i in range(0, 256, 16))
    return (
        "#pragma once\n#include <stdint.h>\n"
        "static const int16_t ki_logpcm_table[256]={\n" + ",\n".join(rows) + "\n};\n"
    )


def bank_header(frames):
    return (
        "#pragma once\n"
        "static const struct {unsigned key,frames;} ki_vadpcm_bank[]={\n"
        + "".join(f"{{0x{key},{frames[key]}}},\n" for key in sorted(frames))
        + "};\n"
    )


def make_logpcm(windows, romfs):
    """Encode the windows in WINDOWS into ROMFS/logpcm; return the two headers."""
    table, encode = codec()
    kernel = filter_kernel()
    directory = romfs / "logpcm"
    directory.mkdir(parents=True)
    frames = {}
    for key in LOGPCM_STREAMS:
        source = windows / f"{key}.wav"
        frames[key] = stream_frames(source)
        payload = encode_stream(source, frames[key], encode, kernel)
        assert len(payload) == (frames[key] * 128 + 1023) & ~1023
        (directory / f"{key}.pcm").write_bytes(payload)
    return bank_header(frames), logpcm_table_header(table)


def read_gym_streams(trace):
    """Split dcs_streams frames output into (key, header, frame records)."""
    offset = 0
    while offset < len(trace):
        key, count = struct.unpack_from(">IH", trace, offset)
        header = trace[offset + 6 : offset + 22]
        offset += 22
        records = []
        for _ in range(count):
            (coefficients,) = struct.unpack_from(">H", trace, offset + 80)
            size = GYM_RECORD_BYTES + 4 * coefficients
            records.append(trace[offset : offset + size])
            offset += size
        yield key, header, records
    assert offset == len(trace)


def pack_gym(trace):
    """Return gym-native-audio.bin and its page directory header."""
    data = bytearray()
    tracks = []
    for key, header, records in read_gym_streams(trace):
        pages = []
        for first in range(0, len(records), GYM_FRAMES_PER_PAGE):
            group = records[first : first + GYM_FRAMES_PER_PAGE]
            offsets = []
            body = bytearray()
            for record in group:
                offsets.append(GYM_PAGE_HEADER + len(body))
                body.extend(record)
            offsets.extend([0] * (GYM_FRAMES_PER_PAGE - len(offsets)))
            page = struct.pack(f">{GYM_FRAMES_PER_PAGE}H", *offsets).ljust(GYM_PAGE_HEADER, b"\0")
            page += body + bytes(-len(page + body) % 16)
            assert len(page) <= GYM_PAGE_BYTES
            pages.append((len(data), len(page)))
            data.extend(page)
        tracks.append((key, len(records), header, pages))
    assert [f"{key:06x}" for key, *_ in tracks] == list(GYM_STREAMS)
    return bytes(data), gym_pages_header(tracks)


def read_gym_pages(header):
    """Read (byte offset, byte count) pairs in bank order from gym_pages_header."""
    arrays = re.findall(r"\bboxing_gym_pages_([0-9a-f]+)\s*\[\s*\]\s*=\s*\{([^;]*)\}\s*;", header)
    if tuple(key for key, _ in arrays) != GYM_STREAMS:
        raise ValueError("Expected Gym and Temple page directories in asset order")

    pages = []
    cursor = 0
    entry = r"\{\s*(\d+)\s*,\s*(\d+)\s*\}"
    for key, body in arrays:
        if not re.fullmatch(rf"\s*{entry}(?:\s*,\s*{entry})*\s*,?\s*", body):
            raise ValueError(f"Invalid music page directory for stream {key}")
        for offset, size in re.findall(entry, body):
            start, count = int(offset), int(size)
            if start != cursor or not 0 < count <= GYM_PAGE_BYTES or count % 16:
                raise ValueError(f"Invalid music page for stream {key} at offset {start}")
            pages.append((start, count))
            cursor += count
    return pages


def gym_pages_header(tracks):
    lines = [
        "#pragma once\n",
        '#include "boxing_gym_native_audio.h"\n',
        "struct BoxingGymTrack {\n",
        "    uint32_t key;\n",
        "    uint16_t frames,pages;\n",
        "    uint8_t header[16];\n",
        "    const KiBoxingGymAudioPage *directory;\n",
        "};\n",
        "struct BoxingGymFrame {\n",
        "    uint32_t off_before,buf_before,off_after,buf_after;\n",
        "    uint16_t before_bands[16],after_bands[16], count;\n",
        "    uint8_t bits_before,bits_after;\n",
        "};\n",
        f"static_assert(sizeof(BoxingGymFrame)=={GYM_RECORD_BYTES});\n",
    ]
    for key, _, _, pages in tracks:
        lines.append(f"static constexpr KiBoxingGymAudioPage boxing_gym_pages_{key:06x}[]={{\n")
        lines.extend(f"    {{{location},{size}}},\n" for location, size in pages)
        lines.append("};\n")
    # The track table lists the four Temple streams before the three Gym streams.
    order = sorted(tracks, key=lambda track: GYM_STREAMS.index(f"{track[0]:06x}") < 3)
    lines.append("static constexpr BoxingGymTrack boxing_gym_tracks[]={\n")
    for key, frames, header, pages in order:
        values = ",".join(map(str, header))
        lines.append(
            f"    {{0x{key:06x},{frames},{len(pages)},{{{values}}},boxing_gym_pages_{key:06x}}},\n"
        )
    lines.append("};\n")
    return "".join(lines)
