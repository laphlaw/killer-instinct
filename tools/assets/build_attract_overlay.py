#!/usr/bin/env python3
"""Extract original attract biography/name text and typing controls to a local header."""

import argparse, hashlib, json, struct
from pathlib import Path
import arcade_ram


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ram", type=Path, default=arcade_ram.SELECTION)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    r = a.ram.read_bytes()
    ram_sha256 = arcade_ram.check_selection(r)
    h = "/* Generated original29200/29fdc text data; native clocks remain provisional. */\n#pragma once\n"
    h += "typedef struct {int x,y;unsigned count;const unsigned char *const *lines;} KiAttractText;\n"
    blocks = []
    for repeat in range(2):
        for i in range(10):
            ptr = (
                struct.unpack_from("<I", r, 0x40C70 + i * 4)[0]
                if not repeat
                else struct.unpack_from("<I", r, 0x3DC10 + (87 + i) * 28 + 12)[0]
            )
            at = ptr - 0x88000000
            x, y, count = struct.unpack_from("<hhI", r, at)
            assert 0 < count < 20
            lines = []
            for j in range(count):
                loc = struct.unpack_from("<I", r, at + 8 + j * 4)[0] - 0x88000000
                end = r.index(0, loc + 3)
                data = r[loc : end + 1]
                assert len(data) < 100 and data[1] < 5
                name = f"ki_attract_text_{repeat}_{i}_{j}"
                h += f"static const unsigned char {name}[]={{" + ",".join(map(str, data)) + "};\n"
                lines.append(name)
            name = f"ki_attract_lines_{repeat}_{i}"
            h += f"static const unsigned char *const {name}[]={{" + ",".join(lines) + "};\n"
            blocks.append(f"{{{x},{y},{count},{name}}}")
    h += "static const KiAttractText ki_attract_text[20]={" + ",".join(blocks) + "};\n"
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(h)
    print(
        json.dumps(
            dict(
                passed=True,
                blocks=20,
                source_ram_sha256=ram_sha256,
                header_sha256=hashlib.sha256(h.encode()).hexdigest(),
            )
        )
    )


if __name__ == "__main__":
    main()
