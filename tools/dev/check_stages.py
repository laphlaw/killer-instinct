#!/usr/bin/env python3
"""Check that every stage table follows the stage lists and no code compares a stage to a number."""

import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
CHECKED = ("core", "runtime", "platform")
SUFFIXES = (".c", ".cpp", ".h", ".inc", ".m")
# Comments and string or character literals.
NOT_CODE = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)
STAGE = (
    r"(?:(?<![\w.>])(?:\w+(?:\[[^\]]*\])?(?:->|\.))*\w*(?i:stage|arena)(?:_id)?(?:\[[^\]]*\])?"
    r"(?![\w(])|\bki_stage_original\(\))"
)
NUMBER = r"(?:0[xX][\da-fA-F]+|\d+)[uUlL]*\b(?!\.)"
OPERATOR = r"(?:==|!=|<=|>=|<(?!<)|>(?!>))"
COMPARISON = re.compile(
    rf"(?:{STAGE}|(?<!\w)\(\s*{STAGE}\s*\))\s*(?P<op>{OPERATOR})\s*(?P<n>{NUMBER})"
    rf"|(?<![\w.]){NUMBER}\s*{OPERATOR}\s*{STAGE}"
)
SWITCH = re.compile(rf"switch\s*\(\s*{STAGE}\s*\)\s*\{{(?P<body>[^}}]*)")


def stage_numbers(text):
    """Yield (position, text) for each comparison of a stage or arena to a number."""
    code = NOT_CODE.sub(lambda m: re.sub(r"[^\n]", " ", m[0]), text)
    for match in COMPARISON.finditer(code):
        # A signed lookup result is tested for "found"; no stage ID is negative.
        if (match["op"], match["n"]) not in ((">=", "0"), ("<", "0")):
            yield match.start(), match[0]
    for match in SWITCH.finditer(code):
        case = re.search(rf"\bcase\s+{NUMBER}", match["body"])
        if case:
            yield match.start("body") + case.start(), case[0]


def check_comparisons():
    names = subprocess.run(
        ["git", "ls-files", "-z", *CHECKED], cwd=ROOT, check=True, capture_output=True, text=True
    ).stdout.split("\0")
    found = []
    for name in names:
        path = ROOT / name
        if not name.endswith(SUFFIXES) or "third_party/" in name or not path.is_file():
            continue
        text = path.read_text()
        for position, what in stage_numbers(text):
            found.append(f"{name}:{text.count(chr(10), 0, position) + 1}: {' '.join(what.split())}")
    assert not found, "Use a name from core/stages.h:\n" + "\n".join(found)


def read(name):
    return (ROOT / name).read_text()


def stage_list(name, macro):
    """Return {NAME: (code, id, label)} from an X-macro list."""
    body = re.search(rf"#define {macro}\(X\)(.*?)\n\n", read(name), re.S)[1]
    rows = re.findall(r'X\((\w+), (\w+), (\d+), "([^"]+)"\)', body)
    stages = {row[0]: (row[1], int(row[2]), row[3]) for row in rows}
    assert len(stages) == len(rows) == body.count("X(")
    assert all(stage == code.upper() for stage, (code, _, _) in stages.items())
    for column in range(3):
        assert len({row[column] for row in stages.values()}) == len(stages)
    return stages


def order(macro):
    body = re.search(
        rf"#define {macro}\(X\)(.*?)\n\n", read("platform/desktop/game/desktop_stages.h"), re.S
    )[1]
    return re.findall(r"X\((\w+)\)", body)


def check_tables():
    ki1 = stage_list("core/stages.h", "KI1_STAGES")
    ki2 = stage_list("platform/desktop/ki2/ki2_stages.h", "KI2_STAGES")
    assert {row[1] for row in ki1.values()} == {*range(16), 20}, "Arcade IDs"
    labels = [row[2] for row in ki1.values()]
    assert labels == sorted(labels), "KI1 stages are listed in menu order"

    # Asset keys by stage name, from the N64 stage tables.
    n64 = {}
    for name in ("arena_catalog.h", "special_stages.h"):
        rows = re.findall(
            r'\{KI1_STAGE_(\w+),\s+"[^"]+",\s+"/(\w+)/cache\.bin"',
            read("platform/n64/src/arenas/" + name),
        )
        assert not n64.keys() & dict(rows).keys()
        n64.update(rows)
    assert n64.keys() == ki1.keys(), "N64 stages"

    # The desktop table, in its own order.
    table = read("platform/desktop/game/stage.c")
    table = table[table.index("} stages[] = {") : table.index("KI2_STAGE_PACK_CATALOG(")]
    rows = re.findall(r'\{"/(\w+)/cache\.bin",\s+"[^"]+",\s+"[^"]+",\s+"(\w+)"', table)
    assert all(path == key for path, key in rows)
    desktop = dict(zip(order("DESKTOP_KI1_STAGES"), (key for _, key in rows), strict=True))
    assert desktop == n64, "The desktop and N64 tables disagree about an asset"

    pack = json.loads(read("content/packs/stages/ki2/pack.json"))["stages"]
    slots = [ki2[name][1] for name in order("DESKTOP_KI2_STAGES")]
    assert [stage["source_slot"] for stage in pack] == slots, "KI2 pack order"
    assert [stage["key"] for stage in pack] == [f"ki2-{slot}" for slot in slots]
    assert len(slots) == len(ki2)

    # Content files keep the asset keys. Each KI1 stage belongs to the character in its label.
    assigned = json.loads(read("content/enhanced-stage-assignments.json"))["stages"]
    keys = [stage["key"] for stage in assigned]
    assert keys == [*desktop.values(), *(stage["key"] for stage in pack)], "Stage assignments"
    characters = {stage["key"]: stage["characters"] for stage in assigned}
    for name, key in desktop.items():
        owner = re.sub("^chief |combo$", "", ki1[name][2].split(":")[0].lower()).strip()
        assert characters[key] == ([] if owner == "bonus" else [owner]), (name, characters[key])
    cues = json.loads(read("content/music-cues.json"))["stage_quartets"]
    assert cues.keys() <= {*keys} and cues.keys() >= {*desktop.values()}, "Stage music"
    session = read("runtime/session.c")
    pools = session[session.index("ki_session_enhanced_arena") :]
    pools = re.findall(r'"([\w-]+)"', pools[: pools.index("};")])
    assert {*pools} <= {*keys}, "Enhanced stage pools"


def check_rule():
    """The comparison rule itself."""
    for bad in (
        "if (stage == 3) {",
        "game->simulation.stage >= 6",
        "r->arena!=20u",
        "5 == s->config.stage",
        "res_stage == 0x14",
        "original_stage < 6",
        "ki_stage_original() == 9",
        "(stage) == 5",
        "switch (arena) { case 10: break; }",
    ):
        assert list(stage_numbers(bad)), bad
    for good in (
        "stage == KI1_STAGE_CANYON",
        "arena >= 0",
        "stage_fall_ticks == 48",
        "stage_count() == 17",
        "cache_stage(stage) != 0",
        '"stage=3" /* stage == 3 */',
        "s->stage_turn_ticks == 120",
        "switch (arena) { case KI1_STAGE_ALTAR: break; }",
    ):
        assert not list(stage_numbers(good)), good


check_rule()
check_tables()
check_comparisons()
print("STAGES PASS")
