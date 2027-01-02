#!/usr/bin/env python3
"""Package retained original versus or victory clips; no decoded retail data enters Git."""

import argparse, hashlib, json, struct
from pathlib import Path

import arcade_ram

NATIVE_CURSOR = (0, 9, 6, 1, 4, 2, 3, 5, 7, 8, 10)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "--ram",
        type=Path,
        default=arcade_ram.SELECTION,
    )
    ap.add_argument("--disk", type=Path, default=arcade_ram.DISK)
    ap.add_argument("--kind", choices=("versus", "victory"), default="versus")
    ap.add_argument("--include-eyedol", action="store_true", help="Add Eyedol to the victory bank")
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--report", type=Path, required=True)
    ap.add_argument(
        "--header", type=Path, help="Original victory frame/command table for native playback"
    )
    a = ap.parse_args()
    if (a.header or a.include_eyedol) and a.kind != "victory":
        ap.error("--header and --include-eyedol require --kind victory")
    ram = a.ram.read_bytes()
    assert len(ram) == 0x800000
    arcade_ram.check_selection(ram)
    victory = a.kind == "victory"
    raw_actor = NATIVE_CURSOR[:-1] if victory else NATIVE_CURSOR
    frames = (
        (62, 66, 62, 61, 75, 61, 52, 60, 64, 61)
        if victory
        else (47, 47, 47, 47, 47, 47, 47, 45, 47, 47, 46)
    )
    if a.include_eyedol:
        raw_actor += (10,)
        frames += (55,)
    blob = bytearray(360)
    blob[164:292] = ram[0x41470:0x414F0]
    blob[292:356] = ram[0x338C0:0x33900]
    inventory = []
    with a.disk.open("rb") as disk:
        for ch, raw in enumerate(raw_actor):
            descriptor = (
                struct.unpack_from("<H", ram, 0x3DC10 + raw * 28 + 2)[0] if victory else 13 + raw
            )
            sector, count, one, zero = struct.unpack_from("<4I", ram, 0x3D540 + descriptor * 16)
            assert one == 1 and zero == 0
            disk.seek(sector * 512)
            clip = disk.read(count * 512)
            assert len(clip) == count * 512
            assert clip[0] == 3 and struct.unpack_from("<H", clip, 1)[0] == frames[ch]
            offset = len(blob)
            blob.extend(clip)
            struct.pack_into("<3I", blob, 32 + ch * 12, offset, len(clip), frames[ch])
            events = []
            if victory:
                ep = struct.unpack_from("<I", ram, 0x3DC10 + raw * 28 + 8)[0]
                if ep:
                    for i in range(512):
                        at = ep - 0x88000000 + i * 4
                        assert 0 <= at <= len(ram) - 4
                        frame, command = struct.unpack_from("<hH", ram, at)
                        if frame < 0:
                            break
                        assert frame < frames[ch]
                        events.append([frame, command])
                    else:
                        raise ValueError("Unterminated victory audio table")
            inventory.append(
                dict(
                    audio_events=events,
                    native_character=ch,
                    source_actor=raw,
                    descriptor=descriptor,
                    sector=sector,
                    sectors=count,
                    frames=frames[ch],
                    quantization=list(clip[3:5]),
                    sha256=hashlib.sha256(clip).hexdigest(),
                )
            )
    if a.include_eyedol:
        # The last directory word marks the end of the compressed movie data.
        struct.pack_into("<I", blob, 356, len(blob))
    if a.header:
        # Preserve source ordering: tables need not be sorted by frame.
        rows = [
            "/* Generated original victory29f0c events; private retained RAM. */",
            "static const struct { unsigned character,frame,command; } ki_victory_audio[]={",
        ]
        for entry in inventory:
            for frame, command in entry["audio_events"]:
                rows.append(" {%d,%d,%d}," % (entry["native_character"], frame, command))
        rows.append("};")
        a.header.parent.mkdir(parents=True, exist_ok=True)
        a.header.write_text("\n".join(rows) + "\n")
    struct.pack_into(
        "<4s7I",
        blob,
        0,
        b"KIVC" if victory else b"KIMV",
        1,
        len(raw_actor),
        32,
        164,
        292,
        360,
        len(blob),
    )
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_bytes(blob)
    a.report.parent.mkdir(parents=True, exist_ok=True)
    a.report.write_text(
        json.dumps(
            dict(
                source_ram=str(a.ram),
                ram_sha256=hashlib.sha256(ram).hexdigest(),
                source_disk=str(a.disk),
                bytes=len(blob),
                sha256=hashlib.sha256(blob).hexdigest(),
                clips=inventory,
                kind=a.kind,
                scope="Original compressed "
                + a.kind
                + " clips; endings and complete scene/audio acceptance remain open",
            ),
            indent=2,
        )
        + "\n"
    )
    print(json.dumps(dict(bytes=len(blob), clips=len(inventory), frames=sum(frames))))


if __name__ == "__main__":
    main()
