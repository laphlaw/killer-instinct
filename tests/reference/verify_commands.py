#!/usr/bin/env python3
"""Original MAME instruction-boundary contexts vs the native command selector.
This is a captured-context component comparison, not whole gameplay replay.
"""

import argparse, ctypes as C, csv, hashlib, json, re, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from arcade_inputs import require_directory
from core_paths import core_path


class Actor(C.Structure):
    _fields_ = (
        [
            (n, C.c_uint8)
            for n in (
                "character",
                "flags",
                "hit_action",
                "action",
                "hits",
                "links",
                "charge_count",
                "state_dc",
                "second_bar",
                "danger",
                "finish",
            )
        ]
        + [(n, C.c_uint16) for n in ("life_q8", "danger_ticks")]
        + [("shadow_height_q8", C.c_int32)]
    )


class Context(C.Structure):
    _fields_ = (
        [("history", C.POINTER(C.c_uint32))]
        + [(n, C.c_uint) for n in ("cursor", "player", "stance")]
        + [("facing", C.c_int), ("distance_q8", C.c_int32), ("self", Actor), ("opponent", Actor)]
        + [(n, C.c_uint16) for n in ("permission_mask", "command_mask", "ultra_mode")]
        + [
            (n, C.c_uint8)
            for n in ("gate", "pending", "pending_metadata", "selection_ff", "global_finish_625e")
        ]
        + [(n, C.c_uint) for n in ("pressed", "released")]
        + [("owned_projectile", C.c_bool)]
    )


class Result(C.Structure):
    _fields_ = (
        [("candidate", C.c_uint32), ("action", C.c_int)]
        + [(n, C.c_uint) for n in ("metadata", "release", "error")]
        + [("matched", C.c_bool)]
    )


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def scalar_line(line):
    return {k: int(v, 16) for k, v in re.findall(r"(\w+)=([0-9a-fA-F]+)(?:\s|$)", line)}


def actor(raw):
    a = Actor()
    for name, off in zip(
        (
            "character",
            "flags",
            "hit_action",
            "action",
            "hits",
            "links",
            "charge_count",
            "state_dc",
            "second_bar",
            "danger",
            "finish",
        ),
        (0, 0x2C, 0x1D, 0x1E, 0x8D, 0xB9, 0xBB, 0xDC, 0x8F, 0xE4, 0x91),
    ):
        setattr(a, name, raw[off])
    a.life_q8 = int.from_bytes(raw[0x54:0x56], "little")
    a.danger_ticks = int.from_bytes(raw[0x92:0x94], "little")
    a.shadow_height_q8 = int.from_bytes(raw[0x98:0x9C], "little", signed=True)
    return a


def events(path):
    current = None
    for line in path.read_text().splitlines():
        kind = line.split(" ", 1)[0]
        if kind in ("ENTER", "PENDING"):
            assert current is None, ("unfinished original call", path, line)
            current = {"kind": kind, "entry": scalar_line(line), "attempts": []}
        elif kind in ("SELF", "OTHER"):
            assert current is not None
            raw = line.split("actor=", 1)[1].split()[1:]
            assert len(raw) == 64, (path, kind, len(raw))
            header = scalar_line(line)
            assert (header["n"], header["actor"]) == (
                current["entry"]["n"],
                current["entry"]["actor"],
            )
            current[kind.lower()] = b"".join(int(w, 16).to_bytes(4, "little") for w in raw)
        elif kind == "ATTEMPT":
            assert current is not None
            record = scalar_line(line)
            assert (record["n"], record["actor"]) == (
                current["entry"]["n"],
                current["entry"]["actor"],
            )
            current["attempts"].append(record)
        elif kind == "RETURN":
            assert current is not None
            record = scalar_line(line)
            assert (record["n"], record["actor"]) == (
                current["entry"]["n"],
                current["entry"]["actor"],
            )
            current["return"] = record
            yield current
            current = None
    assert current is None, ("missing return", path)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--reference-dir", type=Path, help="Root of the saved arcade captures")
    ap.add_argument("--captures", type=Path, help="Override the specific capture set directory")
    modes = ap.add_mutually_exclusive_group()
    modes.add_argument("--controlled", action="store_true")
    modes.add_argument("--eyedol", action="store_true")
    ap.add_argument("--label", default="after")
    ap.add_argument("--output", type=Path)
    args = ap.parse_args()
    relative = (
        "full-content/eyedol-command-context-v2"
        if args.eyedol
        else "commands-controlled"
        if args.controlled
        else "commands"
    )
    if args.captures is None:
        lab = (
            require_directory(ap, args.reference_dir, "--reference-dir", "ARCADE_REFERENCE_DIR")
            / "native-macos"
            / relative
        )
    else:
        lab = args.captures.expanduser().resolve()
    paths = sorted(lab.glob("*-events.log"))
    expected_count = 2 if args.eyedol else 7 if args.controlled else 18
    if len(paths) != expected_count:
        ap.error(f"Expected {expected_count} command traces in {lab}, found {len(paths)}")
    command_data = ROOT / "build/generated/command_data.h"
    if not command_data.is_file():
        ap.error(f"Missing generated command data: {command_data}")
    output = (
        args.output
        or ROOT
        / "build/reference"
        / f"commands-{Path(relative).name}-{args.label}-verification.json"
    )
    reports = []
    programs = set()
    matched = set()
    total_attempts = 0
    total_calls = 0
    with tempfile.TemporaryDirectory(prefix="ki-commands-") as tmp:
        libpath = Path(tmp) / "commands.so"
        abi = Path(tmp) / "abi.c"
        lines = ["#include <stddef.h>", '#include "core/combat/commands.h"']
        for typ, name in (
            (Actor, "KiCommandActor"),
            (Context, "KiCommandContext"),
            (Result, "KiCommandResult"),
        ):
            lines.append(f'_Static_assert(sizeof({name})=={C.sizeof(typ)},"{name}");')
            for f, _ in typ._fields_:
                lines.append(
                    f'_Static_assert(offsetof({name},{f})=={getattr(typ, f).offset},"{name}.{f}");'
                )
        abi.write_text("\n".join(lines) + "\n")
        subprocess.run(
            [
                "cc",
                "-std=c11",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-O2",
                "-shared",
                "-fPIC",
                "-I" + str(ROOT),
                str(core_path(ROOT, "commands.c")),
                str(abi),
                "-o",
                str(libpath),
            ],
            check=True,
        )
        lib = C.CDLL(str(libpath))
        lib.ki_commands_select.argtypes = [C.POINTER(Context)]
        lib.ki_commands_select.restype = Result
        lib.ki_commands_test.argtypes = [C.POINTER(Context), C.c_uint32]
        lib.ki_commands_test.restype = Result
        for path in paths:
            name = path.name.removesuffix("-events.log")
            source = lab / (name + ".csv")
            ringpath = lab / (name + "-rings.bin")
            rows = list(csv.DictReader(source.open()))
            rings = ringpath.read_bytes()
            assert len(rings) == len(rows) * 2048
            if args.eyedol:
                assert name in ("lp", "lk-held") and len(rows) == 101
                for n, row in enumerate(rows):
                    held = (
                        1
                        if name == "lp" and n - 1 == 10
                        else 8
                        if name == "lk-held" and 10 <= n - 1 < 26
                        else 0
                    )
                    assert (int(row["port1"]), int(row["port2"])) == (1023 ^ held, 1023), (
                        name,
                        n,
                        "actual port isolation",
                    )
            errors = []
            calls = attempts = checks = 0
            branches = {
                "press": 0,
                "release": 0,
                "pending_retry": 0,
                "queued": 0,
                "gate_rejected": 0,
                "dispatched": 0,
            }
            selected = []

            def check(n, field, native, original):
                nonlocal checks
                checks += 1
                if native != original:
                    errors.append(
                        {"input_row": n, "field": field, "native": native, "original": original}
                    )

            for event in events(path):
                e = event["entry"]
                end = event["return"]
                n = e["n"]
                p = (e["actor"] - 0x8808BC00) // 256
                assert p in (0, 1)
                assert int(rows[n]["n"]) == n
                # The sampler appends before this actor call. Frame n captures the ring
                # immediately before its input is applied; corroborate this exact relation.
                assert e["cursor"] == (int(rows[n]["history_offset"]) + 4) & 1023, (
                    name,
                    n,
                    e["cursor"],
                    rows[n]["history_offset"],
                )
                hist = list(struct.unpack_from("<256I", rings, n * 2048 + p * 1024))
                hist[((e["cursor"] - 4) & 1023) // 4] = e["word"]
                assert hist == list(
                    struct.unpack_from("<256I", rings, (n + 1) * 2048 + p * 1024)
                ), (name, n, "ring reconstruction")
                history = (C.c_uint32 * 256)(*hist)
                if event["kind"] == "ENTER":
                    assert e["stance"] in (0, 2, 3)
                raw = event["self"]
                ctx = Context(
                    history=history,
                    cursor=e["cursor"] // 4,
                    player=p,
                    stance={0: 0, 2: 1, 3: 2}.get(e["stance"], 0),
                    facing=int.from_bytes(raw[0x24:0x25], "little", signed=True),
                    distance_q8=C.c_int32(e["distance"]).value,
                    self=actor(raw),
                    opponent=actor(event["other"]),
                    permission_mask=int.from_bytes(raw[0x50:0x52], "little"),
                    command_mask=int.from_bytes(raw[0x52:0x54], "little"),
                    ultra_mode=e["mode"],
                    gate=raw[0xA8],
                    pending=raw[0xA9],
                    pending_metadata=raw[0xAB],
                    selection_ff=raw[0xFF],
                    global_finish_625e=e["finish"],
                    pressed=e["pressed"] & 63,
                    released=e["release"] & 63,
                )
                if args.eyedol:
                    assert (raw[0], event["other"][0]) == ((11, 6) if p == 0 else (6, 11))
                if event["kind"] == "PENDING":
                    ctx.pressed = ctx.released = 0
                    branches["pending_retry"] += 1
                elif ctx.pressed:
                    branches["press"] += 1
                else:
                    branches["release"] += 1
                for original in event["attempts"]:
                    address = original["candidate"]
                    r = lib.ki_commands_test(C.byref(ctx), address)
                    programs.add(address)
                    attempts += 1
                    check(n, f"{address:08x}.error", r.error, 0)
                    check(n, f"{address:08x}.matched", bool(r.matched), original["result"] == 0)
                    check(n, f"{address:08x}.action", r.action, original["action"])
                    check(n, f"{address:08x}.metadata", r.metadata, original["meta"])
                    if original["result"] == 0:
                        matched.add(address)
                before_gate = ctx.gate
                r = lib.ki_commands_select(C.byref(ctx))
                calls += 1
                expected = C.c_int32(end["action"]).value
                check(n, "selector.error", r.error, 0)
                check(n, "action", r.action, expected)
                if expected >= 0:
                    check(n, "metadata", r.metadata, end["meta"])
                    branches["dispatched"] += 1
                    selected.append(
                        {
                            "input_row": n,
                            "action": expected,
                            "candidate": f"{r.candidate:08x}",
                            "release": r.release,
                        }
                    )
                elif r.matched:
                    if ctx.pending:
                        branches["queued"] += 1
                    elif before_gate:
                        branches["gate_rejected"] += 1
                for field, column in [
                    ("gate", "gate"),
                    ("pending", "pending"),
                    ("pending_metadata", "pending_meta"),
                    ("selection_ff", "ff"),
                ]:
                    check(n, field, getattr(ctx, field), end[column])
                check(n, "masks", ctx.permission_mask | (ctx.command_mask << 16), end["masks"])
            assert calls, (name, "no original selector calls")
            total_calls += calls
            total_attempts += attempts
            reports.append(
                {
                    "name": name,
                    "source": str(path),
                    "sha256": sha(path),
                    "input_sha256": sha(source),
                    "rings_sha256": sha(ringpath),
                    "calls": calls,
                    "candidate_attempts": attempts,
                    "comparisons": checks,
                    "branches": branches,
                    "selected": selected,
                    "error_count": len(errors),
                    "first_errors": errors[:8],
                }
            )
            print(
                name,
                "PASS" if not errors else str(len(errors)) + " errors " + str(errors[:2]),
                calls,
                attempts,
            )
        assert len(reports) == expected_count, "Incomplete original fixture set"
        if args.eyedol:
            assert 0 in programs and 0 not in matched, "Null must be attempted and rejected"
            assert any(
                s["action"] == 1 for r in reports if r["name"] == "lp" for s in r["selected"]
            )
        report = {
            "scope": "Original MAME debugger instruction-boundary contexts and full ring snapshots vs pure native selector. Inputs are scripted, original RAM/registers/code are not changed. Native receives captured original actor/global/history context; comparison is recognition and gate/pending side effects, not independent match replay or special execution. The selector is connected to native gameplay, but these supplied-context checks do not establish action playback. Only observed candidates/branches are runtime-verified.",
            "native_library_sha256": sha(libpath),
            "source_sha256": {
                str(p.relative_to(ROOT)): sha(p)
                for p in [
                    core_path(ROOT, "commands.c"),
                    core_path(ROOT, "commands.h"),
                    ROOT / "tools/assets/extract_commands.py",
                    ROOT / "tools/verify/measure_commands.lua",
                    Path(__file__).resolve(),
                    ROOT / "build/generated/command_data.h",
                ]
            },
            "trials": reports,
            "calls": total_calls,
            "candidate_attempts": total_attempts,
            "unique_attempted_programs": len(programs),
            "unique_matched_programs": len(matched),
            "matched_programs": [f"{p:08x}" for p in sorted(matched)],
            "passed": bool(reports) and all(not r["error_count"] for r in reports),
        }
    if args.controlled:
        report["scope"] = (
            "Controlled original selector gate/flag/pending contexts (explicit memory seeds recorded by measure_commands.lua), not input-only acceptance. Native receives captured original actor/global/history contexts. Recognition plus gate/pending/mask/FF side effects only; no special-script or whole-match claim."
        )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n")
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
