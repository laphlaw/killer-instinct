#!/usr/bin/env python3
"""Package original attract opening/title and character bio streams; retail bytes stay ignored/local."""

import argparse, hashlib, json, struct
from pathlib import Path

import arcade_ram

ROOT = Path(__file__).resolve().parents[2]
IDS = (81, 77, 82, 76, 83, 85, *range(87, 97))  # Original3daf8 opening;85 is the recurring title.


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument(
        "--ram",
        type=Path,
        default=arcade_ram.SELECTION,
    )
    p.add_argument("--disk", type=Path, default=arcade_ram.DISK)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--header", type=Path, required=True)
    p.add_argument("--report", type=Path, required=True)
    a = p.parse_args()
    r = a.ram.read_bytes()
    arcade_ram.check_selection(r)
    assert struct.unpack_from("<7h", r, 0x3DAF8) == (81, 77, 82, 76, -1, 83, 85)
    scenes = []
    assets = {}
    events = []
    with a.disk.open("rb") as disk:
        for id in IDS:
            flags, asset, clock, ep, tp, hold, rect, extra = struct.unpack_from(
                "<HH6I", r, 0x3DC10 + id * 28
            )
            assert clock in (860000, 1720000)
            if id < 87:
                assert not tp and not rect and not extra
            else:
                assert tp and rect == 1 and hold == 520 and extra in (0x8803DABC, 0x8803DAD4)
            x, y, x1, y1 = struct.unpack_from("<4h", r, 0x3DA74 + rect * 8)
            frames = 0
            for index in range(asset, asset + 1 + (flags & 7)):
                sector, n, one, zero = struct.unpack_from("<4I", r, 0x3D540 + index * 16)
                assert one == 1 and zero == 0
                disk.seek(sector * 512)
                raw = disk.read(n * 512)
                assert len(raw) == n * 512 and raw[0] == 3
                at = 5
                for _ in range(6):
                    at += 2 + struct.unpack_from("<H", raw, at)[0]
                bits = int.from_bytes(raw[at : at + 7], "little")
                assert (
                    bits & 0xFFFFFFFF == 0x56494D31
                    and (bits >> 32) & 4095 == (240 if id >= 87 else 320)
                    and (bits >> 44) & 4095 == (176 if id >= 87 else 240)
                )
                count = struct.unpack_from("<H", raw, 1)[0]
                frames += count
                assets[index] = (raw, count, sector)
            ev = []
            if ep:
                for j in range(512):
                    frame, command = struct.unpack_from("<hH", r, ep - 0x88000000 + j * 4)
                    if frame < 0:
                        break
                    assert frame < frames
                    ev.append([frame, command])
                    events.append((len(scenes), frame, command))
                else:
                    raise ValueError("unterminated events")
            scenes.append(
                dict(
                    id=id,
                    asset=asset,
                    segments=(flags & 7) + 1,
                    frames=frames,
                    cadence=clock // 430000,
                    hold=hold,
                    x=x,
                    y=y,
                    events=ev,
                )
            )
    table = 224
    start = table + len(assets) * 16
    blob = bytearray(start)
    blob[32:160] = r[0x41470:0x414F0]
    blob[160:224] = r[0x338C0:0x33900]
    for i, (asset, (raw, frames, sector)) in enumerate(sorted(assets.items())):
        struct.pack_into("<4I", blob, table + i * 16, asset, len(blob), len(raw), frames)
        blob.extend(raw)
    struct.pack_into("<4s7I", blob, 0, b"KIAT", 2, len(blob), len(assets), 32, 160, table, start)
    header = "/* Generated original3daf8 /3dc10 metadata; native cadence remains provisional. */\n#pragma once\n"
    header += (
        "static const KiAttractScene ki_attract_scenes[]={\n"
        + "".join(
            " {"
            + ",".join(
                str(s[k])
                for k in ("id", "asset", "segments", "frames", "cadence", "hold", "x", "y")
            )
            + "},\n"
            for s in scenes
        )
        + "};\n"
    )
    header += (
        "static const struct {unsigned scene,frame,command;} ki_attract_events[]={\n"
        + "".join(" {%d,%d,%d},\n" % e for e in events)
        + "};\n"
    )
    for path, data in [(a.output, blob), (a.header, header.encode())]:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    report = dict(
        passed=True,
        ram=str(a.ram),
        ram_sha256=hashlib.sha256(r).hexdigest(),
        source_script="0x8803daf8",
        scenes=scenes,
        assets=[
            dict(id=k, frames=v[1], sector=v[2], sha256=hashlib.sha256(v[0]).hexdigest())
            for k, v in sorted(assets.items())
        ],
        bytes=len(blob),
        sha256=hashlib.sha256(blob).hexdigest(),
        exclusions=[
            "Native cadence/idle policy/CPU demo are provisional, not exact arcade attract timing",
            "Character text/ranking/operator/complete arcade sequence remain outside this movie repair",
        ],
    )
    a.report.parent.mkdir(parents=True, exist_ok=True)
    a.report.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(dict(passed=True, scenes=len(scenes), streams=len(assets), bytes=len(blob))))


if __name__ == "__main__":
    main()
