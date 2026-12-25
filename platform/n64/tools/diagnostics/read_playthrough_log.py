#!/usr/bin/env python3
"""Decode a SummerCart KIPF###.BIN file into JSON."""

import argparse
import json
import struct
import sys
from pathlib import Path

HEADER = struct.Struct(">21I")
BIN = struct.Struct(">4I")
SAMPLE = struct.Struct(">3I11H2B")
COVERAGE_COUNT = struct.Struct(">I")
DIP_COUNTS = struct.Struct(">2I")
KPF1 = 0x4B504631
KPF2 = 0x4B504632
KPF3 = 0x4B504633
HEADER_KEYS = (
    "magic",
    "bytes",
    "bout",
    "stage",
    "p1",
    "p2",
    "winner",
    "phase",
    "start_tick",
    "end_tick",
    "frames",
    "intervals",
    "elapsed_us",
    "late",
    "peak_us",
    "bin_width_us",
    "bins",
    "events",
    "peaks",
    "omitted_events",
    "load_us",
)
BIN_KEYS = ("intervals", "elapsed_us", "late", "peak_us")
SAMPLE_KEYS = (
    "elapsed_us",
    "tick",
    "interval_us",
    "p1_input",
    "p2_input",
    "p1_action",
    "p2_action",
    "hit_serial",
    "distance",
    "effects",
    "cpu_us",
    "draw_us",
    "sprite_us",
    "hud_us",
    "flags",
    "projectiles",
)
CANYON_RENDER_PATHS = {1: "direct_rgba", 2: "danger_rgba", 3: "generic_bgr", 4: "world_skipped"}


def decode(data):
    bouts = []
    offset = 0
    while len(data) - offset >= HEADER.size:
        bout = dict(zip(HEADER_KEYS, HEADER.unpack_from(data, offset), strict=True))
        end = offset + bout["bytes"]
        sample_end = (
            offset
            + HEADER.size
            + BIN.size * bout["bins"]
            + SAMPLE.size * (bout["events"] + bout["peaks"])
        )
        if (
            bout["magic"] not in (KPF1, KPF2, KPF3)
            or sample_end + 4 > end
            or end > len(data)
            or data[end - 4 : end] != b"KPFE"
            or bout["bins"] > 128
            or bout["events"] > 128
            or bout["peaks"] > 64
        ):
            break
        coverage = 0
        coverage_start = sample_end
        if bout["magic"] in (KPF2, KPF3):
            coverage_start += COVERAGE_COUNT.size
            if coverage_start + 4 > end:
                break
            (coverage,) = COVERAGE_COUNT.unpack_from(data, sample_end)
        dip_start = coverage_start + coverage * SAMPLE.size
        dips = omitted_dips = 0
        if bout["magic"] == KPF3:
            if dip_start + DIP_COUNTS.size + 4 > end:
                break
            dips, omitted_dips = DIP_COUNTS.unpack_from(data, dip_start)
            dip_start += DIP_COUNTS.size
        if coverage > bout["bins"] or dips > 128 or dip_start + dips * SAMPLE.size + 4 != end:
            break
        bout["coverage"] = coverage
        bout["dips"] = dips
        bout["omitted_dips"] = omitted_dips
        cursor = offset + HEADER.size
        for key, layout, fields in (
            ("bins", BIN, BIN_KEYS),
            ("events", SAMPLE, SAMPLE_KEYS),
            ("peaks", SAMPLE, SAMPLE_KEYS),
            ("coverage", SAMPLE, SAMPLE_KEYS),
            ("dips", SAMPLE, SAMPLE_KEYS),
        ):
            count = bout.pop(key)
            if key == "coverage":
                cursor = coverage_start
            elif key == "dips":
                cursor = dip_start
            bout[key] = [
                dict(zip(fields, layout.unpack_from(data, cursor + i * layout.size), strict=True))
                for i in range(count)
            ]
            if layout is SAMPLE and bout["magic"] == KPF3 and bout["stage"] == 5:
                for row in bout[key]:
                    path = CANYON_RENDER_PATHS.get(row["flags"] >> 3)
                    if path:
                        row["canyon_render_path"] = path
                        row["flags"] &= 7
            cursor += count * layout.size
        bout["fps"] = (
            bout["intervals"] * 1_000_000 / bout["elapsed_us"] if bout["elapsed_us"] else None
        )
        for bucket in bout["bins"]:
            elapsed = bucket["elapsed_us"]
            bucket["fps"] = bucket["intervals"] * 1_000_000 / elapsed if elapsed else None
        bout["peaks"].sort(key=lambda row: row["elapsed_us"])
        del bout["magic"], bout["bytes"]
        bouts.append(bout)
        offset = end
    return {"bouts": bouts, "unread_bytes": len(data) - offset}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    output = decode(args.log.read_bytes())
    print(json.dumps(output, indent=2))
    if output["unread_bytes"]:
        print("The log ends with an incomplete or invalid bout.", file=sys.stderr)
    return 0 if output["bouts"] else 1


if __name__ == "__main__":
    sys.exit(main())
