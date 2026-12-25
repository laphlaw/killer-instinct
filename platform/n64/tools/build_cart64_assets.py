#!/usr/bin/env python3
"""Stage exact current non-FMV assets for a <=64MiB cartridge candidate.

Eight whole resident stage banks use pinned SDK LZ4; random-seek fighter/audio,
fall caches and all other inputs remain raw. Host roundtrip/size evidence only;
native decompression, game flow and final ROM capacity are separate gates.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from n64_sdk import LIBDRAGON_SRC, N64_INST

ROOT = Path(__file__).resolve().parents[3]
SDK = LIBDRAGON_SRC
MKASSET = N64_INST / "bin/mkasset"
OWNER = ROOT / "build/macos-original-ai-glacius/KIPrototype.app/Contents/Resources/assets"
STAGES = (
    "canyon",
    "castle",
    "catwalk",
    "factory",
    "glacius",
    "gym",
    "lava",
    "reactor",
    "ruins",
    "skull",
    "stage6",
    "stage7",
    "stage8",
    "stage9",
    "statue",
    "street",
    "temple",
)
PACKED = frozenset(("canyon", "reactor", "ruins", "skull", "stage6", "stage7", "stage8", "stage9"))
CHIPS = (10, 11, 12, 13, 33, 34, 35, 36)
ORIGINALS = tuple(
    sorted(
        [f"{s}/cache.bin" for s in STAGES]
        + [f"audio/u{c}-l1" for c in CHIPS]
        + [
            "stage6/fall.bin",
            "stage7/fall.bin",
            "stage7/palette.bin",
            "stage8/fall.bin",
            "stage9/fall.bin",
            "fighter-stream.bin",
            "fighter-effects.bin",
            "combo.bin",
            "hud.bin",
            "hit-effects.bin",
            "selection-art.bin",
            "selection-ui.bin",
        ]
    )
)
EXTRAS = ("stage8/fall-cache.bin", "stage9/fall-cache.bin", "ending-metadata.bin")
BANK_BYTES = 2344064
CAPACITY = 64 * 1024 * 1024


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def generated(source, relative):
    path = source / relative
    if relative in ("selection-art.bin", "selection-ui.bin", "ending-metadata.bin"):
        path = source / "selection" / relative
    return path


def dca_header(path, flags=0x15):
    data = path.read_bytes()
    assert data[:4] == b"DCA5" and data[4] == flags, "Unexpected SDK DCA5 flags"
    at = 5
    values = []
    for _ in range(3):
        value = shift = 0
        while True:
            assert at < len(data) and shift < 35
            part = data[at]
            at += 1
            value |= (part & 127) << shift
            if part < 128:
                break
            shift += 7
        values.append(value)
    compressed, decoded, margin = values
    assert len(data) == ((at + 1) & ~1) + compressed
    # Exact pinned src/asset_internal.h:asset_buf_size arithmetic:8-byte assembly
    # overrun,4-byte compressed input alignment,16-byte overall cache alignment.
    needed = decoded + margin + 8
    needed += (-(needed - compressed)) & 3
    needed = (needed + 15) & ~15
    return dict(
        format="DCA5",
        codec={0x15: "LZ4HC", 0x27: "aPLib"}[flags],
        flags=data[4],
        window_bytes={0x15: 65536, 0x27: 262144}[flags],
        compressed_payload_bytes=compressed,
        decoded_bytes=decoded,
        inplace_margin=margin,
        required_capacity=needed,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--source-root", type=Path, default=ROOT / "assets/generated")
    parser.add_argument("--owner-assets", type=Path, default=OWNER)
    parser.add_argument("--reserve-bytes", type=int, default=2 * 1024 * 1024)
    args = parser.parse_args()
    output = args.output.resolve()
    report_path = args.report.resolve()
    source = args.source_root.resolve()
    owner = args.owner_assets.resolve()
    allowed = (ROOT / "build/n64").resolve()
    if output == allowed or not output.is_relative_to(allowed) or output.is_symlink():
        parser.error("Staging must be a dedicated directory below build/n64")
    if report_path.is_relative_to(output):
        parser.error("Report must be outside staging")
    if not 0 < args.reserve_bytes < CAPACITY:
        parser.error("Invalid code/container reserve")
    assert len(ORIGINALS) == 37 and len(set(ORIGINALS)) == 37
    owner_files = [p for p in owner.rglob("*") if p.is_file()]
    assert len(owner_files) == 41 and sum(p.stat().st_size for p in owner_files) == 107730303
    owner_non = {
        str(p.relative_to(owner)) for p in owner_files if not p.name.endswith("movies.bin")
    }
    assert owner_non == set(ORIGINALS)
    sources = {relative: generated(source, relative) for relative in (*ORIGINALS, *EXTRAS)}
    pins = {str(p): sha(p) for p in sources.values()}
    for relative in ORIGINALS:
        assert sha(sources[relative]) == sha(owner / relative), relative
    assert sum(sources[r].stat().st_size for r in ORIGINALS) == 70616711
    source_pins = {
        str(p): sha(p)
        for p in [
            Path(__file__),
            MKASSET,
            SDK / "src/asset.c",
            SDK / "src/asset_internal.h",
            SDK / "tools/common/assetcomp.c",
            ROOT / "platform/n64/tools/stage_romfs.py",
        ]
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    report_path.parent.mkdir(parents=True, exist_ok=True)
    rows = []
    commands = []
    with tempfile.TemporaryDirectory(prefix="ki-cart64-pack-", dir=output.parent) as temporary:
        temporary = Path(temporary)
        staging = temporary / "prepared"
        staging.mkdir()
        for relative, input_path in sources.items():
            destination = staging / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            raw_bytes = input_path.stat().st_size
            compressed = relative.endswith("/cache.bin") and relative.split("/")[0] in PACKED
            record = dict(
                relative_path=relative,
                input_path=str(input_path),
                input_bytes=raw_bytes,
                decoded_sha256=pins[str(input_path)],
                compressed=compressed,
            )
            if compressed:
                command = [
                    str(MKASSET),
                    "-c",
                    "1",
                    "-w",
                    "64",
                    "-o",
                    str(destination.parent),
                    str(input_path),
                ]
                subprocess.run(command, check=True, capture_output=True)
                commands.append(command)
                codec = dca_header(destination)
                assert (
                    codec["decoded_bytes"] == raw_bytes and codec["required_capacity"] <= BANK_BYTES
                )
                verify = temporary / "roundtrip" / relative
                verify.parent.mkdir(parents=True, exist_ok=True)
                command = [str(MKASSET), "-c", "0", "-o", str(verify.parent), str(destination)]
                subprocess.run(command, check=True, capture_output=True)
                commands.append(command)
                assert verify.read_bytes() == input_path.read_bytes(), relative
                record.update(codec, roundtrip_sha256=sha(verify), roundtrip_passed=True)
            else:
                shutil.copyfile(input_path, destination)
                assert sha(destination) == pins[str(input_path)]
                if relative.endswith("/cache.bin"):
                    record.update(decoded_bytes=raw_bytes, required_capacity=raw_bytes)
            record.update(
                packed_bytes=destination.stat().st_size,
                packed_sha256=sha(destination),
                saved_bytes=raw_bytes - destination.stat().st_size,
            )
            rows.append(record)
        total = sum(r["packed_bytes"] for r in rows)
        assert total <= CAPACITY - args.reserve_bytes, (total, args.reserve_bytes)
        output.mkdir(parents=True, exist_ok=True)
        for relative in sources:
            destination = output / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            if destination.is_symlink():
                raise AssertionError("Refuse staged symlink: " + str(destination))
            shutil.copyfile(staging / relative, destination)
        # Reuse the established explicit-manifest pruning, including stale FMV caches.
        prune = report_path.with_name(report_path.stem + "-staging.json")
        command = [
            "python3",
            str(ROOT / "platform/n64/tools/stage_romfs.py"),
            "--report",
            str(prune),
            str(output),
            *[str(output / r) for r in sources],
        ]
        subprocess.run(command, check=True, capture_output=True)
        for row in rows:
            assert sha(output / row["relative_path"]) == row["packed_sha256"]
    for path, digest in {**pins, **source_pins}.items():
        assert sha(Path(path)) == digest, path
    bank_rows = [r for r in rows if r["relative_path"].endswith("/cache.bin")]
    report = dict(
        passed=True,
        scope=__doc__,
        staging=str(output),
        files=rows,
        original_files=37,
        files_count=len(rows),
        original_non_fmv_bytes=70616711,
        additional_payload_bytes=sum(sources[r].stat().st_size for r in EXTRAS),
        raw_payload_bytes=sum(r["input_bytes"] for r in rows),
        packed_payload_bytes=total,
        saved_bytes=sum(r["saved_bytes"] for r in rows),
        capacity_bytes=CAPACITY,
        code_container_reserve=args.reserve_bytes,
        remaining_after_reserve=CAPACITY - total - args.reserve_bytes,
        compressed_banks=len(PACKED),
        bank_capacity=BANK_BYTES,
        max_stage_required_capacity=max(r["required_capacity"] for r in bank_rows),
        max_compressed_stage_required_capacity=max(
            r["required_capacity"] for r in bank_rows if r["compressed"]
        ),
        no_fmv_payloads=True,
        fighter_audio_random_seek_raw=True,
        commands=commands,
        input_identities=pins,
        tool_sdk_identities=source_pins,
        sdk_revision=subprocess.check_output(
            ["git", "-C", str(SDK), "rev-parse", "HEAD"], text=True
        ).strip(),
        staging_receipt=str(prune),
        staging_receipt_sha256=sha(prune),
        native_decompression=False,
        gameplay=False,
        hardware=False,
        final_rom_capacity_verified=False,
    )
    report_path.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            {
                k: report[k]
                for k in [
                    "passed",
                    "staging",
                    "files_count",
                    "packed_payload_bytes",
                    "saved_bytes",
                    "remaining_after_reserve",
                    "max_stage_required_capacity",
                    "max_compressed_stage_required_capacity",
                ]
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
