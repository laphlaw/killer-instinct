import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from core_paths import core_path
from arcade_inputs import REFERENCE_DIR
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import argparse, json, hashlib, subprocess

R = Path(__file__).resolve().parents[2]
P = R
P3 = REFERENCE_DIR / "cpu-ai-recon/2026-10-12-pass3"
REF = P3 / "character-sound-data-candidate-v1"
pa = argparse.ArgumentParser()
pa.add_argument("--output", type=Path, required=True)
pa.add_argument("--control-corpus", type=Path)
a = pa.parse_args()
O = a.output
assert not O.exists()
O.mkdir(parents=True)
T = P / "tests/core/cpu_ai_character_sound_data.c"
C = core_path(P, "character_sound_data.c")
CORPUS = P3 / "character-sound-candidate-v1/source-v3/corpus.txt"
CELLS = REF / "cells.txt"
MARKER = "character sound data: 1923 cells +3322 retained selector cases, metadata/order/partial/restore/CPP-ready PASS"
sha = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
source = C.read_text()
mutants = [
    (
        "native_root_index",
        "0x88033d70u + (uint32_t)s->original_id * 4u",
        "0x88033d70u + (uint32_t)t * 4u",
    ),
    ("wrong_count_cell", "value = e->count;", "value = e->selector;"),
    (
        "wrong_choice_offset",
        "value = v->commands[e->offset + choice];",
        "value = v->commands[choice];",
    ),
    (
        "wrong_row_stride",
        "uint32_t next = cursor + 4u + (uint32_t)e->count * 2u;",
        "uint32_t next = cursor + 2u + (uint32_t)e->count * 2u;",
    ),
    (
        "fake_fourbyte_terminator",
        "if (address == s->terminator) {",
        "if (address == s->terminator || address == s->terminator + 2u) {",
    ),
    (
        "false_output_zero",
        "    if (!out || (address & 1u) || !ki_character_sound_data_valid(v)) {",
        "    if (out) *out = 0;\n    if (!out || (address & 1u) || !ki_character_sound_data_valid(v)) {",
    ),
    (
        "drop_overlap_check",
        "if ((uint64_t)s->start < other_end &&",
        "if (false && (uint64_t)s->start < other_end &&",
    ),
    (
        "drop_duplicate_ids",
        "(ids & (1u << s->original_id))",
        "(false && (ids & (1u << s->original_id)))",
    ),
    ("drop_range_partition", "range->start != next_entry", "(false && range->start != next_entry)"),
    ("drop_term_value_guard", "s->terminator_value != 0u", "(false && s->terminator_value != 0u)"),
]
for name, x, y in mutants:
    assert source.count(x) == 1, (name, source.count(x))
files = [
    C,
    core_path(P, "character_sound_data.h"),
    T,
    R / "tests/core/character_sound_data_owner.cpp",
    R / "tests/core/character_sound_data_link.c",
    P / "tools/assets/extract_audio.py",
    R / "build/generated/audio_data.h",
    REF / "generated/inventory.json",
    CELLS,
    CORPUS,
    core_path(R, "character_sound.c"),
    core_path(R, "character_sound.h"),
    core_path(R, "cpu_ai.c"),
    core_path(R, "cpu_ai.h"),
    R / "tests/core/cpu_ai_character_sound.c",
    R / "platform/desktop/game/audio.cpp",
    Path(__file__),
]
if a.control_corpus:
    files.append(a.control_corpus)
before = {str(p): sha(p) for p in files}
common = [
    "-g",
    "-Wall",
    "-Wextra",
    "-Werror",
    "-pedantic",
    "-ffp-contract=off",
    "-fsanitize=address,undefined",
    "-fno-sanitize-recover=all",
    "-fno-omit-frame-pointer",
    "-I" + str(P),
    "-I" + str(P / "core"),
    "-I" + str(R / "build/generated"),
    "-I" + str(R),
    "-I" + str(R / "core"),
]
flags = ["-std=c11", *common]


def run(cmd):
    q = subprocess.run(list(map(str, cmd)), capture_output=True, text=True)
    return {
        "command": list(map(str, cmd)),
        "returncode": q.returncode,
        "output": q.stdout + q.stderr,
    }


def check(opt):
    out = O / opt
    out.mkdir()
    rows = []
    for name, x, y in [("control", "", ""), *mutants]:
        q = out / name
        q.mkdir()
        s = q / "character_sound_data.c"
        s.write_text(source if name == "control" else source.replace(x, y))
        log = [
            run(
                [
                    "clang",
                    *flags,
                    "-" + opt,
                    s,
                    core_path(R, "character_sound.c"),
                    core_path(R, "cpu_ai.c"),
                    T,
                    "-o",
                    q / "test",
                ]
            )
        ]
        row = {
            "name": name,
            "source_sha256": sha(s),
            "test": str(T),
            "test_sha256": sha(T),
            "compile_success": log[0]["returncode"] == 0,
            "log": log,
            "status": "FAIL",
        }
        if row["compile_success"]:
            log.append(
                run(
                    [
                        q / "test",
                        (a.control_corpus or CORPUS) if name == "control" else CORPUS,
                        CELLS,
                    ]
                )
            )
            row["assertion_rejected"] = (
                log[-1]["returncode"] != 0
                and "Assertion failed:" in log[-1]["output"]
                and not any(
                    x in log[-1]["output"]
                    for x in ("AddressSanitizer", "UndefinedBehaviorSanitizer", "runtime error:")
                )
            )
            row["control_marker"] = MARKER in log[-1]["output"]
            row["status"] = (
                "PASS"
                if (
                    log[-1]["returncode"] == 0 and row["control_marker"]
                    if name == "control"
                    else row["assertion_rejected"]
                )
                else "FAIL"
            )
        (q / "receipt.json").write_text(json.dumps(row, indent=2) + "\n")
        rows.append(row)
        print(opt, name, row["status"], flush=True)
        if name == "control" and row["status"] != "PASS":
            return rows
    # Actual distinct C and C++ translation units linked together, generatedbank only inC++owner.
    q = out / "cpp_link"
    q.mkdir()
    log = []
    for compiler, std, src, obj in [
        ("clang", "-std=c11", C, "data.o"),
        ("clang", "-std=c11", R / "tests/core/character_sound_data_link.c", "main.o"),
        ("clang++", "-std=c++17", R / "tests/core/character_sound_data_owner.cpp", "owner.o"),
    ]:
        log.append(run([compiler, std, *common, "-" + opt, "-c", src, "-o", q / obj]))
    if all(x["returncode"] == 0 for x in log):
        log.append(
            run(
                [
                    "clang++",
                    "-fsanitize=address,undefined",
                    q / "data.o",
                    q / "main.o",
                    q / "owner.o",
                    "-o",
                    q / "test",
                ]
            )
        )
    if len(log) == 4 and log[-1]["returncode"] == 0:
        log.append(run([q / "test"]))
    symbols = {}
    if len(log) == 5 and log[-1]["returncode"] == 0:
        for obj in ["data.o", "main.o", "owner.o"]:
            nm = run(["nm", q / obj])
            assert nm["returncode"] == 0
            symbols[obj] = nm["output"]
        assert all("ki_audio_commands" not in symbols[obj] for obj in ["data.o", "main.o"])
        payload_symbols = [
            line.split()[-1]
            for line in symbols["owner.o"].splitlines()
            if line.split() and not line.split()[-1].startswith("___asan_")
        ]
        assert sum(name.endswith("ZL17ki_audio_commands") for name in payload_symbols) == 1
    row = {
        "name": "cpp_link",
        "status": "PASS"
        if len(log) == 5
        and log[-1]["returncode"] == 0
        and "C/C++ one-bank link: 11 roots +1912 cells PASS" in log[-1]["output"]
        else "FAIL",
        "log": log,
        "symbols": symbols,
    }
    (q / "receipt.json").write_text(json.dumps(row, indent=2) + "\n")
    rows.append(row)
    print(opt, "cpp_link", row["status"], flush=True)
    # Unchanged generic selector still accepts3333, including separate syntheticprovider domains.
    q = out / "unchanged_selector3333"
    q.mkdir()
    log = [
        run(
            [
                "clang",
                *flags,
                "-" + opt,
                core_path(R, "character_sound.c"),
                core_path(R, "cpu_ai.c"),
                R / "tests/core/cpu_ai_character_sound.c",
                "-o",
                q / "test",
            ]
        )
    ]
    if not log[-1]["returncode"]:
        log.append(run([q / "test", CORPUS]))
    row = {
        "name": "unchanged_selector3333",
        "status": "PASS"
        if len(log) == 2
        and log[-1]["returncode"] == 0
        and "character sound: 3333 cases" in log[-1]["output"]
        else "FAIL",
        "log": log,
    }
    (q / "receipt.json").write_text(json.dumps(row, indent=2) + "\n")
    rows.append(row)
    print(opt, row["name"], row["status"], flush=True)
    return rows


with ThreadPoolExecutor(max_workers=2) as pool:
    results = dict(zip(("O1", "O2"), pool.map(check, ("O1", "O2"))))
after = {str(p): sha(p) for p in files}
ok = before == after and all(row["status"] == "PASS" for rows in results.values() for row in rows)
r = {
    "status": "PASS" if ok else "FAIL",
    "control_test": str(T),
    "test_sha256": sha(T),
    "required_marker": MARKER,
    "control_corpus": str(a.control_corpus or CORPUS),
    "control_first": True,
    "mutants_attempted": sum(
        row["name"] not in ["control", "cpp_link", "unchanged_selector3333"]
        for rows in results.values()
        for row in rows
    ),
    "sources_stable": before == after,
    "sources_before": before,
    "sources_after": after,
    "results": results,
    "scope": "Private unused borroweddata accessor/header formatter; no Game/schema/default/audio/clock/provider/capture",
}
(O / "receipt.json").write_text(json.dumps(r, indent=2) + "\n")
assert ok
