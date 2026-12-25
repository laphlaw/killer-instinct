#!/usr/bin/env python3
"""Re-encode the approved cartridge streams from the original-color frame cache."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import ctypes
import hashlib
import json
from pathlib import Path
import struct
import subprocess

import numpy as np

from compression_libs import compression_library


def decode_frames(cache, entries, width, height, lz4):
    size = width * height * 2
    raw = bytearray()
    buffer = ctypes.create_string_buffer(size)
    for offset, length, _ in entries:
        record = cache[offset : offset + length]
        assert record.startswith(b"DCA5") and record[4] >> 4 == 1
        compressed = 0
        for shift, value in enumerate(record[5:10]):
            compressed |= (value & 127) << (shift * 7)
            if value < 128:
                break
        assert 0 < compressed < len(record)
        assert lz4.LZ4_decompress_safe(record[-compressed:], buffer, compressed, size) == size
        raw.extend(buffer.raw)
    pixels = np.frombuffer(raw, dtype=">u2")
    rgb = np.stack([(pixels >> shift) & 31 for shift in (0, 5, 10)], axis=-1).astype(np.uint8)
    return ((rgb << 3) | (rgb >> 2)).tobytes()


def encode_video(command, rgb, expected, name):
    # SIMD scaling and MPEG transforms differ across x86 and ARM. libx264
    # detects CPU features separately, so disable its assembly below too.
    result = subprocess.run(
        ["ffmpeg", "-cpuflags", "0", *command], input=rgb, stdout=subprocess.PIPE, check=True
    )
    video = result.stdout
    digest = hashlib.sha256(video).hexdigest()
    if len(video) != expected["bytes"] or digest != expected["sha256"]:
        raise ValueError(
            f"{name}: FFmpeg produced {len(video)} bytes (SHA-256 {digest}), "
            f"expected {expected['bytes']} bytes (SHA-256 {expected['sha256']}). "
            "Check your FFmpeg and libx264 versions."
        )
    return video


def approved_stream(clip, crf, cache, first, entries, lz4):
    name = clip["id"]
    width, height = clip["width"], clip["height"]
    count, cadence = clip["frames"], clip["ticks_per_frame"]
    rgb = decode_frames(cache, entries[first : first + count], width, height, lz4)
    assert len(rgb) == count * width * height * 3
    command = [
        "-nostdin",
        "-v",
        "error",
        "-f",
        "rawvideo",
        "-pixel_format",
        "rgb24",
        "-video_size",
        f"{width}x{height}",
        "-framerate",
        f"58981/{1000 * cadence}",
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
        str(crf),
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
        "asm=0:no-deblock=1:no-info=1:slices=1:weightp=1:cabac=0:8x8dct=0",
        "-color_range",
        "pc",
        "-colorspace",
        "bt709",
        # Drop the x264 version string in the encoder SEI. The packer adds
        # libdragon's own slice-size SEI after validating the stream.
        "-bsf:v",
        "filter_units=remove_types=6",
        "-f",
        "h264",
        "pipe:1",
    ]
    expected = clip["encodes"][str(crf)]
    return name, encode_video(command, rgb, expected, name)


def approved_mpeg1(clip, expected, cache, first, entries, lz4, quantizer):
    width, height = clip["width"], clip["height"]
    rgb = decode_frames(cache, entries[first : first + clip["frames"]], width, height, lz4)
    if "crop" in expected:
        cropped_width, cropped_height, x, y = expected["crop"]
        frames = np.frombuffer(rgb, dtype=np.uint8).reshape(clip["frames"], height, width, 3)
        assert not (
            frames[:, :y].any()
            or frames[:, y + cropped_height :].any()
            or frames[:, :, :x].any()
            or frames[:, :, x + cropped_width :].any()
        ), clip["id"]
        rgb = frames[:, y : y + cropped_height, x : x + cropped_width].tobytes()
        width, height = cropped_width, cropped_height
    size = f"{expected['size']}:" if "size" in expected else ""
    scale = f"scale={size}out_color_matrix=bt601:out_range=limited"
    if "scale_flags" in expected:
        scale += f":flags={expected['scale_flags']}"
    filters = f"{scale},format=yuv420p"
    if "denoise" in expected:
        filters += f",hqdn3d={expected['denoise']}"
    # Rate-distortion decisions pair with trellis quantization to keep sharp
    # color boundaries at the approved stream size.
    quality_options = ["-mbd", "rd", "-trellis", "1"] if expected.get("trellis") else []
    # Smaller slices let the cartridge decoder yield between rows of macroblocks.
    slices = ["-slices", str(expected["slices"])] if "slices" in expected else []
    command = [
        "-v",
        "error",
        "-nostdin",
        "-f",
        "rawvideo",
        "-pixel_format",
        "rgb24",
        "-video_size",
        f"{width}x{height}",
        "-framerate",
        "30000/1001",
        "-i",
        "pipe:0",
        "-vf",
        filters,
        "-c:v",
        "mpeg1video",
        "-an",
        "-threads",
        "1",
        "-g",
        str(expected.get("gop", 24)),
        "-bf",
        "0",
        "-q:v",
        str(quantizer),
        *quality_options,
        *slices,
        "-f",
        "mpeg1video",
        "pipe:1",
    ]
    return clip["id"], encode_video(command, rgb, expected, clip["id"])


def approved_motion_ending(clip, expected, cache, first, entries, lz4):
    name = clip["id"]
    width, height = clip["width"], clip["height"]
    count, cadence = clip["frames"], clip["ticks_per_frame"]
    rgb = decode_frames(cache, entries[first : first + count], width, height, lz4)
    size = expected.get("size", "256:192")
    interpolation = (
        f"scale={size}:flags=lanczos:out_color_matrix=bt601:out_range=limited,"
        "format=yuv420p,tpad=stop_mode=clone:stop=3,"
        "minterpolate=fps=30000/1001:mi_mode=mci:mc_mode=aobmc:me_mode=bidir:vsbmc=1"
    )
    if "luma_scale" in expected:
        interpolation += f",lutyuv=y=16+(val-16)*{expected['luma_scale']}"
    output_frames = count * cadence // 2
    command = [
        "-nostdin",
        "-v",
        "error",
        "-f",
        "rawvideo",
        "-pixel_format",
        "rgb24",
        "-video_size",
        f"{width}x{height}",
        "-framerate",
        f"60000/{cadence * 1001}",
        "-i",
        "pipe:0",
        "-filter_threads",
        "1",
        "-vf",
        interpolation,
        "-an",
        "-frames:v",
        str(output_frames),
        "-c:v",
        "mpeg1video",
        "-threads",
        "1",
        "-g",
        str(expected.get("gop", 48)),
        "-bf",
        "0",
        "-q:v",
        str(expected["quality"]),
        "-f",
        "mpeg1video",
        "pipe:1",
    ]
    video = encode_video(command, rgb, expected, name)
    assert video.count(b"\0\0\1\0") == output_frames, name
    return name, video


def encode(args):
    catalog = json.loads(args.catalog.read_text())
    approved = catalog["budget_modes"]["6.25"]["clips"]
    lz4 = ctypes.CDLL(compression_library("lz4", args.lz4))
    lz4.LZ4_decompress_safe.argtypes = [
        ctypes.c_char_p,
        ctypes.c_void_p,
        ctypes.c_int,
        ctypes.c_int,
    ]
    args.output.mkdir(parents=True, exist_ok=True)
    mpeg = {}
    if args.attract_mpeg1:
        mpeg = catalog["attract_mpeg1"]
    elif args.versus_mpeg1:
        mpeg = catalog["versus_mpeg1"]
    elif args.eyedol_victory:
        eyedol = catalog["eyedol_victory"]
        mpeg = {eyedol["id"]: eyedol["mpeg1"]}
    if not mpeg:
        metadata = (args.frames / "ending-metadata.bin").read_bytes()
        expected = catalog["ending_metadata"]
        assert (
            len(metadata) == expected["bytes"]
            and hashlib.sha256(metadata).hexdigest() == expected["sha256"]
        ), (
            f"{args.frames}/ending-metadata.bin does not match the catalog. Rebuild "
            "assets/generated/selection/ending-metadata.bin from the current ending-movies.bin "
            "with python3 platform/n64/tools/prepare_ending_metadata.py, and copy it here if "
            "--frames names another directory."
        )
    if args.eyedol_victory:
        selected = [catalog["eyedol_victory"]]
    else:
        selected = [clip for clip in catalog["clips"] if not mpeg or clip["id"] in mpeg]
    assert len(selected) == len(mpeg or catalog["clips"])
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        tasks = []
        for family in ("selection", "victory", "attract", "ending"):
            if not any(clip["family"] == family for clip in selected):
                continue
            stem = "eyedol-victory" if args.eyedol_victory else family
            cache = (args.frames / f"{stem}-frames.bin").read_bytes()
            magic, version, length, clips, count, w, h, directory = struct.unpack_from(
                ">4s7I", cache
            )
            assert (magic, version, length, directory) == (b"KIVF", 1, len(cache), 32)
            base = directory + clips * 8
            entries = list(struct.iter_unpack(">3I", cache[base : base + count * 12]))
            directory_entries = list(struct.iter_unpack(">2I", cache[directory:base]))
            for clip in selected:
                if clip["family"] != family:
                    continue
                first, frames = directory_entries[0 if args.eyedol_victory else clip["clip"]]
                assert (frames, w, h) == (clip["frames"], clip["width"], clip["height"])
                if mpeg:
                    quantizer = mpeg[clip["id"]].get("quality", 16)
                    task = pool.submit(
                        approved_mpeg1,
                        clip,
                        mpeg[clip["id"]],
                        cache,
                        first,
                        entries,
                        lz4,
                        quantizer,
                    )
                    extension = "m1v"
                elif "mpeg1" in clip:
                    expected = clip["mpeg1"]
                    if clip["ticks_per_frame"] == 2:
                        task = pool.submit(
                            approved_mpeg1,
                            clip,
                            expected,
                            cache,
                            first,
                            entries,
                            lz4,
                            expected["quality"],
                        )
                    else:
                        task = pool.submit(
                            approved_motion_ending, clip, expected, cache, first, entries, lz4
                        )
                    extension = "m1v"
                else:
                    task = pool.submit(
                        approved_stream, clip, approved[clip["id"]], cache, first, entries, lz4
                    )
                    extension = "h264"
                tasks.append((task, extension))
        assert len(tasks) == len(selected)
        for task, extension in tasks:
            name, video = task.result()
            (args.output / f"{name}.{extension}").write_bytes(video)
    if not mpeg:
        (args.output / "ending-metadata.bin").write_bytes(metadata)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("frames", "catalog", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--lz4", metavar="PATH", help="override the lz4 library path")
    codec = parser.add_mutually_exclusive_group()
    codec.add_argument(
        "--attract-mpeg1", action="store_true", help="reproduce the cartridge MPEG-1 attract clips"
    )
    codec.add_argument(
        "--versus-mpeg1",
        action="store_true",
        help="reproduce the cartridge MPEG-1 versus portraits",
    )
    codec.add_argument(
        "--eyedol-victory", action="store_true", help="encode the separate Eyedol victory clip"
    )
    parser.add_argument("--jobs", type=int, default=6)
    args = parser.parse_args()
    encode(args)
