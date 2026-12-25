#!/usr/bin/env python3
"""Package original stage5/20 bundles and initial native parameters, no emulation.

Retail payloads stay in ignored/private assets. This does not accept a native stage.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import time

from decode_layered_stages import descriptor


def sha(data):
    return hashlib.sha256(data).hexdigest()


def initial(ram):
    assert len(ram) == 8388608
    assert struct.unpack_from("<I", ram, 0x352E0)[0] == 4
    assert struct.unpack_from("<I", ram, 0x34F98)[0] == 6
    objects = []
    clouds = []
    for i in range(4):
        ptr = struct.unpack_from("<I", ram, 0x352E4 + i * 4)[0] - 0x88000000
        values = struct.unpack_from("<14i", ram, ptr)
        objects.append((values[0], values[1], values[11], values[12], values[13]))
    for i in range(6):
        ptr = struct.unpack_from("<I", ram, 0x34F9C + i * 4)[0] - 0x88000000
        clouds.append(struct.unpack_from("<7h", ram, ptr))
    palette_ptr = struct.unpack_from("<I", ram, 0x34714 + 2 * 4)[0] - 0x88000000
    return (
        b"".join(struct.pack("<5i", *row) for row in objects),
        b"".join(struct.pack("<7h", *row) for row in clouds),
        ram[palette_ptr : palette_ptr + 64],
    )


def run(args):
    args.output.mkdir(parents=True, exist_ok=False)
    start = time.monotonic()
    pins, outputs, checks = {}, {}, []

    def read(path):
        data = path.read_bytes()
        pins[str(path)] = sha(data)
        return data

    for source in (Path(__file__), Path(__file__).with_name("decode_layered_stages.py")):
        read(source)
    objects, clouds, palette = initial(read(args.ram))
    for stage, count, digest, snapshots in [
        (5, 4020, "22241fa1e12dd15c91b64ecadf8856d78e9a7b4e3d78e32427a7b6e9a02b387d", args.canyon),
        (
            20,
            3212,
            "eea4d5fba326a7f90b2f267fb14f8103d482de193557194984530017a611f00a",
            args.reactor,
        ),
    ]:
        before = read(snapshots[0])
        after = read(snapshots[-1])
        assert initial(before) == initial(after) == (objects, clouds, palette)
        # A round points 0x88034f3c at its variant's descriptor; they are 36
        # bytes apart from 0x88034f50, Canyon first. Read it from there, not
        # from round state a snapshot may not have.
        fields, fp, depth = descriptor(before, 0x88034F50 + 36 * (stage == 20))
        assert depth == struct.unpack("<f", struct.pack("<f", 5.0 if stage == 5 else 2.8))[0]
        payload = before[0x600000 : 0x600000 + count * 512]
        assert len(payload) == count * 512 and sha(payload) == digest
        assert payload == after[0x600000 : 0x600000 + len(payload)]
        description = before[fp - 0x88000000 : fp - 0x88000000 + 36]
        # Header: KILS/version/total/original ID/mode/bundle offset+length/
        # descriptor/palette/objects offset+count/clouds offset+count/reserved3.
        data = bytearray(64)
        desc_offset = len(data)
        data.extend(description)
        palette_offset = len(data)
        data.extend(palette)
        objects_offset = len(data)
        data.extend(objects)
        clouds_offset = len(data)
        data.extend(clouds)
        data.extend(bytes((-len(data)) % 16))
        bundle_offset = len(data)
        data.extend(payload)
        struct.pack_into(
            "<4s15I",
            data,
            0,
            b"KILS",
            1,
            len(data),
            stage,
            int(stage == 20),
            bundle_offset,
            len(payload),
            desc_offset,
            palette_offset,
            objects_offset,
            4,
            clouds_offset,
            6,
            0,
            0,
            0,
        )
        path = args.output / ("canyon.bin" if stage == 5 else "reactor.bin")
        path.write_bytes(data)
        # Independently unpack every region from the saved bytes, including
        # padding and the entire original bundle; no sampled-payload equality.
        saved = path.read_bytes()
        header = struct.unpack_from("<4s15I", saved)
        assert header == (
            b"KILS",
            1,
            len(saved),
            stage,
            int(stage == 20),
            bundle_offset,
            len(payload),
            desc_offset,
            palette_offset,
            objects_offset,
            4,
            clouds_offset,
            6,
            0,
            0,
            0,
        )
        assert saved[desc_offset : desc_offset + 36] == description
        assert saved[palette_offset : palette_offset + 64] == palette
        assert saved[objects_offset : objects_offset + 80] == objects
        assert saved[clouds_offset : clouds_offset + 84] == clouds
        assert saved[clouds_offset + 84 : bundle_offset] == bytes(
            bundle_offset - clouds_offset - 84
        )
        assert saved[bundle_offset:] == payload
        outputs[str(path)] = sha(saved)
        checks.append(
            dict(
                stage=stage,
                mode=int(stage == 20),
                passed=True,
                bytes=len(saved),
                bundle_bytes=len(payload),
                bundle_sha256=digest,
                descriptor=fp,
                fields=fields,
                initial_values_match_original_pre_and_post_reset=True,
                full_saved_regions_exact=True,
            )
        )
    for path, digest in pins.items():
        assert sha(Path(path).read_bytes()) == digest, "Reference changed while consumed"
    report = dict(
        scope="Native asset container, original5/20 full payloads and fresh initial parameters only",
        passed=True,
        source_sha256=sha(Path(__file__).read_bytes()),
        references=pins,
        outputs=outputs,
        checks=checks,
        seconds=time.monotonic() - start,
        native_app_changed=False,
        exclusions=[
            "Initial cloud/object values are boot values, not permission to reset persistent values each match",
            "No host integration or stage/camera/render delivery acceptance",
            "Original absolute bundle pointers are native normalized offsets, never executable code",
        ],
    )
    (args.output / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(dict(passed=True, stages=len(checks), outputs=outputs)))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ram", type=Path, required=True, help="Main RAM snapshot")
    for stage in ("canyon", "reactor"):
        p.add_argument(
            f"--{stage}",
            type=Path,
            nargs="+",
            required=True,
            help=f"RAM with the {stage.title()} stage loaded: one snapshot, "
            "or a pair taken before and after a round reset",
        )
    p.add_argument("--output", type=Path, required=True)
    args = p.parse_args()
    if len(args.canyon) > 2 or len(args.reactor) > 2:
        p.error("--canyon and --reactor take one or two snapshots")
    run(args)
