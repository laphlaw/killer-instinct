#!/usr/bin/env python3
"""Reduce Versus color precision offline; retain every full-size frame and LZ4."""

import argparse
import hashlib
import json
from pathlib import Path
import struct

import numpy as np
from build_movie_cache import SdkLz4, dca_record, fnv1a, sdk_buffer_bytes


def reduce_colors(pixels, bits):
    words = np.frombuffer(pixels, dtype=">u2").astype(np.uint16)
    result = words & 0x8000
    errors = []
    for shift, precision in zip((0, 5, 10), bits):
        original = words >> shift & 31
        levels = (1 << precision) - 1
        # Round to a fixed, evenly spaced palette, then return to BGR555.
        # Keep endpoints (black/white), avoid a darker truncation bias, and
        # use the same mapping on every frame to avoid palette flicker.
        reduced = (((original * levels + 15) // 31) * 31 + levels // 2) // levels
        result |= reduced << shift
        errors.append(np.abs(original.astype(np.int16) - reduced.astype(np.int16)))
    return result.astype(">u2").tobytes(), np.stack(errors)


def pack_colors(source, raw_path, output, codec, bits):
    assert bits in ((5, 5, 4), (4, 5, 4), (4, 4, 4))
    original, raw = source.read_bytes(), raw_path.read_bytes()
    assert struct.unpack_from(">4s7I", original) == (
        b"KIVF",
        1,
        len(original),
        11,
        514,
        160,
        240,
        32,
    )
    assert len(raw) == 514 * 76800
    result = bytearray(original[:6288])
    maximum_error = total_error = active_samples = changed_pixels = 0
    for frame in range(514):
        pixels = raw[frame * 76800 : (frame + 1) * 76800]
        entry = 120 + frame * 12
        assert fnv1a(pixels) == struct.unpack_from(">I", original, entry + 8)[0]
        reduced, error = reduce_colors(pixels, bits)
        before, after = np.frombuffer(pixels, ">u2"), np.frombuffer(reduced, ">u2")
        active = (before & 0x7FFF) != 0
        assert np.array_equal(before & 0x8000, after & 0x8000)
        assert np.all((after[~active] & 0x7FFF) == 0)
        maximum_error = max(maximum_error, int(error.max()))
        total_error += int(error[:, active].sum())
        active_samples += int(active.sum()) * 3
        changed_pixels += int(np.count_nonzero(before != after))
        compressed = codec.compress(reduced)
        assert codec.decompress(compressed, 76800) == reduced
        assert sdk_buffer_bytes(len(compressed), 76800) <= 77056
        record = dca_record(compressed, 76800, 32)
        result.extend(bytes(-len(result) % 16))
        struct.pack_into(">III", result, entry, len(result), len(record), fnv1a(reduced))
        result.extend(record)
    assert maximum_error <= 1
    struct.pack_into(">I", result, 8, len(result))
    output.write_bytes(result)
    report = {
        "rgb_bits": bits,
        "bytes": len(result),
        "original_bytes": len(original),
        "saved_percent": 100 * (1 - len(result) / len(original)),
        "clips": 11,
        "frames": 514,
        "width": 160,
        "height": 240,
        "max_channel_error_out_of_31": maximum_error,
        "mean_active_channel_error_out_of_31": total_error / active_samples,
        "changed_pixels": changed_pixels,
        "lz4_roundtrip_frames": 514,
        "source_sha256": hashlib.sha256(raw).hexdigest(),
        "sha256": hashlib.sha256(result).hexdigest(),
    }
    output.with_suffix(".json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report), flush=True)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--raw", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--library", type=Path, required=True)
    parser.add_argument("--bits", choices=("554", "454", "444"), required=True)
    args = parser.parse_args()
    pack_colors(
        args.source,
        args.raw,
        args.output,
        SdkLz4(args.library.resolve(), 32),
        tuple(map(int, args.bits)),
    )
