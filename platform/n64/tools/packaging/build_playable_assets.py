#!/usr/bin/env python3
"""Build the N64 asset bundle, assets.dfs, and its six tables from the generated assets.

Reads the assets the arcade asset rules make (assets/generated, the fighter
banks and core/generated/hud_data.h), packs them as the N64 game reads them
and checks every member and table against playable_assets.json. Writes the
outputs only if they all match.

The 2025 narration (assets/generated/audio/ultra64-2025.wav) comes from
tools/assets/make_ultra64_2025.py. Without it the bundle has no
ultra64-voice.ulaw and the N64 plays the original narration; the manifest pins
that bundle too.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
sys.path.insert(0, str(HERE.parent))

from playable_assets import MANIFEST  # noqa: E402
import playable_audio  # noqa: E402
import playable_hud  # noqa: E402
from pack_altar_warp import WARP_ARENAS, pack as pack_warp  # noqa: E402
from pack_canyon_sky import pack_canyon  # noqa: E402
from pack_coliseum_sky import pack_coliseum  # noqa: E402
from pack_sky_platform_frames import pack_sky_platform  # noqa: E402
from pack_thunder_glow import pack as pack_thunder_glow  # noqa: E402

# Files copied as they are.
COPIED = (
    *(f"audio/u{chip}-l1" for chip in (10, 11, 12, 13, 33, 34, 35, 36)),
    "combo.bin",
    "hit-effects.bin",
    "hud.bin",
    "stage6/fall.bin",
    "stage7/fall.bin",
    "stage7/palette.bin",
    "stage8/cache.bin",
    "stage8/fall.bin",
    "stage8/fall-cache.bin",
    "stage9/fall.bin",
    "stage9/fall-cache.bin",
)
SELECTION = ("records-attract.bin", "selection-art.bin", "selection-ui.bin")

# libdragon asset compression (mkasset level, window in KiB) of the stage
# banks the game loads whole, and of the cabinet title.
COMPRESSED = {
    **{
        f"{stage}/cache.bin": (2, 256)
        for stage in "castle factory glacius lava ruins skull statue street".split()
    },
    **{f"{stage}/cache.bin": (1, 64) for stage in "catwalk gym temple stage6 stage7".split()},
    "cabinet-title.bin": (2, 4),
}
# Banks repacked before compression.
REPACKED = {
    "canyon/cache.bin": pack_canyon,
    "reactor/cache.bin": pack_coliseum,
    "stage9/cache.bin": pack_sky_platform,
}
REPACKED_COMPRESSION = (2, 64)

# The bundle holds the start of each fighter bank. cart64_fmv.py checks that the
# full bank begins with it and replaces it.
FIGHTER_BANK_PREFIX = {"fighter-stream.bin": 30268084, "fighter-effects.bin": 2357928}
# The bundle's ending directory leaves out the three Eyedol ending clips.
# cart64_fmv.py replaces it with the full ending-metadata.bin.
EYEDOL_ENDING_CLIPS = range(0x2A, 0x2D)

OUTPUTS = (
    "assets.dfs",
    "audio-vadpcm-bank.h",
    "audio_logpcm_table.h",
    "reactor_hud_spans_data.h",
    "storm_hud_peak_data.h",
    "storm_hud_peak_palette.inc",
    "thunder_glow_data.h",
)
# The member pack_ultra64_voice.py writes.
VOICE = "ultra64-voice.ulaw"
GYM_PAGES = ROOT / "platform/n64/src/audio/boxing_gym_native_audio_pages.h"

# The decoder copy dcs_streams.cpp links: hooks after the inverse transform and
# where a 94x frame adds a coefficient to the output buffer.
DCS_HOOKS = (
    (
        "// subclass registration",
        'extern "C" void ki_dcs_window(const uint16_t *, const int *);\n'
        'extern "C" void ki_dcs_coefficient(unsigned, uint16_t);\n'
        "// subclass registration",
    ),
    (
        "    // Mix the previous frame's overlap buffer",
        "    ki_dcs_window(frameBuf, bitRev9);\n    // Mix the previous frame's overlap buffer",
    ),
    (
        "                auto scaledSample = static_cast<uint16_t>(static_cast<int64_t>("
        "SIGNED(curBandOutputBuf[i])) * sampleScalingFactor);\n",
        "                auto scaledSample = static_cast<uint16_t>(static_cast<int64_t>("
        "SIGNED(curBandOutputBuf[i])) * sampleScalingFactor);\n"
        "                ki_dcs_coefficient(outputBufIndex, scaledSample);\n",
    ),
)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def run(*command):
    subprocess.run([str(part) for part in command], check=True, capture_output=True)


def compress(mkasset, source, destination, level, window):
    """Compress SOURCE into DESTINATION and check that it decompresses to SOURCE."""
    work = destination.parent / f".{destination.name}.work"
    work.mkdir()
    raw = source.read_bytes()
    staged = work / destination.name
    staged.write_bytes(raw)
    packed, unpacked = work / "packed", work / "check"
    packed.mkdir()
    unpacked.mkdir()
    # mkasset identifies the basename by looking for a forward slash.
    run(mkasset, "-c", level, "-w", window, "-o", packed, staged.as_posix())
    run(mkasset, "-c", 0, "-o", unpacked, (packed / destination.name).as_posix())
    assert (unpacked / destination.name).read_bytes() == raw, destination
    (packed / destination.name).replace(destination)
    shutil.rmtree(work)


def fighter_bank_prefix(bank, name):
    """Return the bank's first bytes, with the header length changed to match."""
    size = FIGHTER_BANK_PREFIX[name]
    assert bank[:4] in (b"KIFB", b"KIFE") and struct.unpack_from(">I", bank, 12)[0] == len(bank)
    assert len(bank) > size
    prefix = bytearray(bank[:size])
    struct.pack_into(">I", prefix, 12, size)
    return bytes(prefix)


def ending_directory(metadata):
    """Return the ending directory without the Eyedol ending clips."""
    magic, version, _, *fields, first, end = struct.unpack_from("<4s7I", metadata)
    assert magic == b"KIED" and len(metadata) == end
    # The clips are numbered from 0x22, one entry each.
    count = 0
    while struct.unpack_from("<I", metadata, first + 16 * count)[0] == 0x22 + count:
        count += 1
    entries = [struct.unpack_from("<4I", metadata, first + 16 * i) for i in range(count)]
    tail = metadata[first + 16 * count :]
    kept = [entry for entry in entries if entry[0] not in EYEDOL_ENDING_CLIPS]
    assert len(kept) == len(entries) - len(EYEDOL_ENDING_CLIPS)
    directory_end = first + 16 * len(kept) + len(tail)
    offset = directory_end
    directory = bytearray()
    for clip, _, size, frames in kept:
        directory += struct.pack("<4I", clip, offset, size, frames)
        offset += size
    header = struct.pack("<4s7I", magic, version, offset, *fields, first, directory_end)
    return header + metadata[len(header) : first] + directory + tail


def build_dcs_streams(work):
    """Compile dcs_streams.cpp against a copy of the decoder with the hooks added."""
    dcs = ROOT / "third_party/dcs"
    source = (dcs / "DCSDecoderNative.cpp").read_text()
    for mark, replacement in DCS_HOOKS:
        assert source.count(mark) == 1, mark
        source = source.replace(mark, replacement)
    work.mkdir()
    (work / "DCSDecoderNative.cpp").write_text(source)
    program = work / "dcs_streams"
    run(
        os.environ.get("CXX", "c++"),
        "-std=c++20",
        "-O2",
        f"-I{dcs}",
        HERE / "dcs_streams.cpp",
        dcs / "DCSDecoder.cpp",
        work / "DCSDecoderNative.cpp",
        "-o",
        program,
    )
    return program


def make_audio(generated, romfs, work):
    """Write logpcm/ and gym-native-audio.bin; return the bank and table headers."""
    helpers = os.environ.get("KI_NATIVE_HELPERS")
    program = Path(helpers) / "dcs_streams" if helpers else build_dcs_streams(work / "dcs")
    roms = generated / "audio"
    windows = work / "windows"
    windows.mkdir()
    run(program, "windows", roms, windows, *playable_audio.LOGPCM_STREAMS)
    bank, table = playable_audio.make_logpcm(windows, romfs)
    trace = work / "gym-frames.bin"
    run(program, "frames", roms, trace, *playable_audio.GYM_STREAMS)
    gym, pages = playable_audio.pack_gym(trace.read_bytes())
    if pages != GYM_PAGES.read_text():
        raise SystemExit(f"The Boxing Gym audio pages differ from {GYM_PAGES.relative_to(ROOT)}")
    (romfs / "gym-native-audio.bin").write_bytes(gym)
    return bank, table


def stage(args, romfs, work):
    """Fill ROMFS with the bundle's members; return the tables."""
    generated = args.generated
    for name in COPIED:
        (romfs / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(generated / name, romfs / name)
    for name in SELECTION:
        shutil.copyfile(generated / "selection" / name, romfs / name)
    metadata = (generated / "selection/ending-metadata.bin").read_bytes()
    (romfs / "ending-metadata.bin").write_bytes(ending_directory(metadata))
    for name in FIGHTER_BANK_PREFIX:
        bank = (args.fighter_banks / name).read_bytes()
        (romfs / name).write_bytes(fighter_bank_prefix(bank, name))

    repacked = work / "repacked"
    repacked.mkdir()
    jobs = []
    for name, (level, window) in COMPRESSED.items():
        source = generated / ("selection" if name == "cabinet-title.bin" else "") / name
        jobs.append((source, romfs / name, level, window))
    for name, pack in REPACKED.items():
        source = repacked / name.replace("/", "-")
        source.write_bytes(pack((generated / name).read_bytes()))
        jobs.append((source, romfs / name, *REPACKED_COMPRESSION))
    for _, destination, _, _ in jobs:
        destination.parent.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(args.jobs) as pool:
        compressions = [pool.submit(compress, args.mkasset, *job) for job in jobs]
        bank, table = make_audio(generated, romfs, work)
        for job in compressions:
            job.result()

    for arena in sorted(WARP_ARENAS):
        pack_warp(args.mkasset, romfs, arena)
    tables = {"audio-vadpcm-bank.h": bank, "audio_logpcm_table.h": table}
    glow = work / "thunder_glow_data.h"
    pack_thunder_glow(args.mkasset, romfs, glow)
    tables["thunder_glow_data.h"] = glow.read_text()
    if os.environ.get("KI_BUILDER_YEAR") != "original" and args.voice.is_file():
        from pack_ultra64_voice import pack_ultra64_voice

        pack_ultra64_voice(ROOT, romfs, args.voice)
        assert (romfs / VOICE).is_file()
    tables["reactor_hud_spans_data.h"] = playable_hud.coliseum_spans(
        generated / "combo.bin", args.hud_data
    )
    peaks, palette = playable_hud.castle_rooftop_peaks(generated / "combo.bin", args.hud_data)
    tables["storm_hud_peak_data.h"] = peaks
    tables["storm_hud_peak_palette.inc"] = palette
    return tables


def check(romfs, outputs):
    """Return the differences from the manifest, if any."""
    manifest = json.loads(MANIFEST.read_text())
    bundle = manifest["assets.dfs"]
    members = dict(bundle["members"])
    key = "sha256"
    if not (romfs / VOICE).exists():
        del members[VOICE]
        key = "sha256_original_narration"
    built = {
        path.relative_to(romfs).as_posix(): sha256(path.read_bytes())
        for path in romfs.rglob("*")
        if path.is_file()
    }
    problems = [
        f"member {name}: {'missing' if name not in built else 'differs'}"
        for name, digest in sorted(members.items())
        if built.get(name) != digest
    ]
    problems += [
        f"member {name}: not in the manifest" for name in sorted(built.keys() - members.keys())
    ]
    for name, path in outputs.items():
        expected = bundle[key] if name == "assets.dfs" else manifest[name]["sha256"]
        if sha256(path.read_bytes()) != expected:
            problems.append(f"{name}: differs")
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True, help="directory for the bundle")
    parser.add_argument("--work", type=Path, required=True, help="scratch directory; replaced")
    parser.add_argument("--mkasset", type=Path, required=True)
    parser.add_argument("--mkdfs", type=Path, required=True)
    parser.add_argument("--generated", type=Path, default=ROOT / "assets/generated")
    parser.add_argument(
        "--fighter-banks", type=Path, default=ROOT / "build/fighter-stream-evidence"
    )
    parser.add_argument("--hud-data", type=Path, default=ROOT / "core/generated/hud_data.h")
    parser.add_argument(
        "--voice",
        type=Path,
        default=ROOT / "assets/generated/audio/ultra64-2025.wav",
        help="the 2025 narration; left out if the file does not exist",
    )
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    args = parser.parse_args()

    work = args.work.resolve()
    shutil.rmtree(work, ignore_errors=True)
    romfs = work / "romfs"
    romfs.mkdir(parents=True)
    tables = stage(args, romfs, work)
    outputs = {"assets.dfs": work / "assets.dfs"}
    run(args.mkdfs, outputs["assets.dfs"], romfs)
    for name, text in tables.items():
        outputs[name] = work / name
        outputs[name].write_text(text, newline="\n")
    assert sorted(outputs) == sorted(OUTPUTS)
    problems = check(romfs, outputs)
    if problems:
        sys.exit(
            "The built N64 bundle differs from playable_assets.json; nothing was written.\n  "
            + "\n  ".join(problems)
            + f"\nThe built files are in {work}."
        )
    args.output.mkdir(parents=True, exist_ok=True)
    for name, path in outputs.items():
        path.replace(args.output / name)
    voice = "with" if (romfs / VOICE).exists() else "without"
    print(f"Wrote the N64 bundle {voice} the 2025 narration to {args.output}")


if __name__ == "__main__":
    main()
