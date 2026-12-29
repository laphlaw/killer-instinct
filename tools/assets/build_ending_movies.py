#!/usr/bin/env python3
"""Package retained original ending scripts/streams and numeric native timelines.

Retail bytes and generated metadata stay local; no emulator runs in the app.
"""

import argparse, hashlib, json, struct
from pathlib import Path

import arcade_ram

ROOT = Path(__file__).resolve().parents[2]
BASE = 0x8803CF28
END = 0x880414F0
NATIVE_CURSOR = (0, 9, 6, 1, 4, 2, 3, 5, 7, 8, 10)
# Parts of the window the arcade writes while it runs, so a RAM snapshot holds
# whatever they were when it was taken: a halfword variable, and the variables
# from 0x88040dc8 on with the fade tables the game rebuilds up to 0x88041470.
# runtime/ending.c never reads them (see reads below), so they are zeroed and
# every snapshot gives the same file.
RUNTIME = ((0x8803D53A, 0x8803D53C), (0x88040DC8, 0x88041470))


def reads(r, scene_ids):
    """The window addresses runtime/ending.c reads: credits, colours, the fade
    source tables, and each scene's descriptor, text lines and events."""
    byte = lambda a: r[a - 0x88000000]
    word = lambda a: struct.unpack_from("<I", r, a - 0x88000000)[0]
    seen = set()

    def string(at):
        while byte(at):
            seen.add(at)
            at += 1
        seen.add(at)
        return at

    at = 0x8803CF39
    while byte(at) != 128:
        at = string(at) + 1 if byte(at) else at + 1
        seen.add(at - 1)
    seen.add(at)
    seen.update(range(0x8803DAEC, 0x8803DAEC + 10))
    seen.update(range(0x88041470, 0x88041470 + 128))
    for id in scene_ids:
        descriptor = 0x8803DC10 + id * 28
        seen.update(range(descriptor, descriptor + 28))
        text, events = word(descriptor + 12), word(descriptor + 8)
        if text:
            lines = word(text + 4)
            seen.update(range(text, text + 8 + lines * 4))
            for line in range(lines):
                start = word(text + 8 + line * 4)
                seen.update(range(start, start + 3))
                string(start + 3)
        while events:
            seen.update(range(events, events + 4))
            if struct.unpack_from("<h", r, events - 0x88000000)[0] < 0:
                break
            events += 4
    return seen


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "--ram",
        type=Path,
        default=arcade_ram.SELECTION,
    )
    ap.add_argument("--disk", type=Path, default=arcade_ram.DISK)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--header", type=Path, default=ROOT / "build/generated/ending_data.h")
    ap.add_argument("--report", type=Path, required=True)
    a = ap.parse_args()
    r = a.ram.read_bytes()
    arcade_ram.check_selection(r)
    lists = []
    scenes = []
    assets = {}
    for cursor in NATIVE_CURSOR:
        at = struct.unpack_from("<I", r, 0x3DB7C + 4 * cursor)[0] - 0x88000000
        n = struct.unpack_from("<H", r, at)[0]
        ids = struct.unpack_from("<" + str(n) + "H", r, at + 2)
        assert 2 <= n <= 6 and all(38 <= id <= 70 and id != 67 for id in ids)
        lists.append(ids)
    assert lists[-1] == (68, 69, 70)
    scene_ids = [*range(32, 67), *lists[-1]]
    assert sorted(id for row in lists for id in row) == scene_ids[6:]
    with a.disk.open("rb") as disk:
        for id in scene_ids:
            flags, asset, clock, events, text, hold, rect, extra = struct.unpack_from(
                "<HH6I", r, 0x3DC10 + id * 28
            )
            assert (
                flags in (0, 8, 9)
                and clock in (1720000, 2580000, 3440000)
                and 1 <= hold <= 190
                and extra == 0
            )
            x, y, x1, y1 = struct.unpack_from("<4h", r, 0x3DA74 + 8 * rect)
            frames = 0
            for index in range(asset, asset + 1 + (flags & 7)):
                sector, count, one, zero = struct.unpack_from("<4I", r, 0x3D540 + index * 16)
                assert one == 1 and zero == 0
                disk.seek(sector * 512)
                raw = disk.read(count * 512)
                assert len(raw) == count * 512 and raw[0] == 3
                at = 5
                for _ in range(6):
                    at += 2 + struct.unpack_from("<H", raw, at)[0]
                bits = int.from_bytes(raw[at : at + 7], "little")
                assert bits & 0xFFFFFFFF == 0x56494D31
                w, h = (bits >> 32) & 4095, (bits >> 44) & 4095
                assert (
                    x >= 0
                    and y >= 0
                    and x + ((w + 15) // 16) * 16 <= 320
                    and y + ((h + 15) // 16) * 16 <= 240
                )
                n = struct.unpack_from("<H", raw, 1)[0]
                frames += n
                entry = dict(
                    asset=index,
                    sector=sector,
                    sectors=count,
                    frames=n,
                    width=w,
                    height=h,
                    sha256=hashlib.sha256(raw).hexdigest(),
                )
                if index in assets:
                    assert assets[index][0] == raw
                else:
                    assets[index] = (raw, entry)
            scenes.append(
                dict(
                    id=id,
                    asset=asset,
                    segments=1 + (flags & 7),
                    frames=frames,
                    # In v1.5d, the decoder at 0x88031250 advances every four
                    # refreshes across both boss lists (scenes 32 through 37).
                    # The clock estimate used for the fighter endings gives six.
                    cadence=4 if id < 38 else clock // 430000,
                    hold=hold,
                    x=x,
                    y=y,
                    x1=x1,
                    y1=y1,
                    clear=flags >> 3,
                    events=events,
                    text=text,
                    clock=clock,
                )
            )
    assert len(assets) == 34
    assert sum(v[1]["frames"] for key, v in assets.items() if key >= 40) == 2409
    meta = bytearray(r[BASE - 0x88000000 : END - 0x88000000])
    used = reads(r, scene_ids)
    for start, end in RUNTIME:
        assert not used.intersection(range(start, end))
        meta[start - BASE : end - BASE] = bytes(end - start)
    table = 32 + len(meta)
    start = table + len(assets) * 16 + 64
    blob = bytearray(start)
    blob[32:table] = meta
    blob[table + len(assets) * 16 : start] = r[0x338C0:0x33900]
    inventory = []
    for i, (id, (raw, entry)) in enumerate(sorted(assets.items())):
        struct.pack_into("<4I", blob, table + i * 16, id, len(blob), len(raw), entry["frames"])
        blob.extend(raw)
        inventory.append(entry)
    struct.pack_into("<4s7I", blob, 0, b"KIED", 2, len(blob), 32, BASE, len(meta), table, start)
    header = (
        "/* Generated from pinned original descriptors; numeric timeline only. */\n#pragma once\n"
    )
    header += (
        "static const unsigned ki_ending_lists[][7]={\n"
        + "".join(
            " {" + ",".join(map(str, [len(row), *row, *([0] * (6 - len(row)))])) + "},\n"
            for row in lists
        )
        + "};\n"
    )
    header += (
        "static const KiEndingSceneInfo ki_ending_scenes[]={\n"
        + "".join(
            " {"
            + ",".join(
                str(s[k])
                for k in (
                    "id",
                    "asset",
                    "segments",
                    "frames",
                    "cadence",
                    "hold",
                    "x",
                    "y",
                    "x1",
                    "y1",
                    "clear",
                )
            )
            + "},\n"
            for s in scenes
            if s["id"] >= 38
        )
        + "};\n"
    )
    header += (
        "static const KiEndingSceneInfo ki_boss_scenes[6]={\n"
        + "".join(
            " {"
            + ",".join(
                str(s[k])
                for k in (
                    "id",
                    "asset",
                    "segments",
                    "frames",
                    "cadence",
                    "hold",
                    "x",
                    "y",
                    "x1",
                    "y1",
                    "clear",
                )
            )
            + "},\n"
            for s in scenes
            if s["id"] < 38
        )
        + "};\n"
    )
    for p, data in [(a.output, bytes(blob)), (a.header, header.encode())]:
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    a.report.parent.mkdir(parents=True, exist_ok=True)
    a.report.write_text(
        json.dumps(
            dict(
                ram=str(a.ram),
                ram_sha256=hashlib.sha256(r).hexdigest(),
                disk=str(a.disk),
                output_sha256=hashlib.sha256(blob).hexdigest(),
                bytes=len(blob),
                header_sha256=hashlib.sha256(header.encode()).hexdigest(),
                lists=lists,
                scenes=scenes,
                assets=inventory,
                scope=(
                    "Original ending data and scripts, measured four-tick boss frames, "
                    "provisional 4/6/8-tick character frames and three-tick holds"
                ),
            ),
            indent=2,
        )
        + "\n"
    )
    print(
        json.dumps(
            dict(
                bytes=len(blob),
                characters=len(lists),
                scenes=len(scenes),
                streams=len(assets),
                frames=sum(v[1]["frames"] for v in assets.values()),
            )
        )
    )


if __name__ == "__main__":
    main()
