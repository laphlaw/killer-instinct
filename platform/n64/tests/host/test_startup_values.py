#!/usr/bin/env python3
"""Check the values the game boots with, from the variables' initialisers.

tests/startup_values.json holds the locked table: setting, the expression that
reads it, the variable that holds it, and its value. This check needs no ROM.
tools/check_startup_values.py reads the same table from a running game.
"""

from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

N64 = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(N64 / "tools"))
import check_startup_values as startup

SOURCES = {
    path: re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(), flags=re.S)
    for path in sorted((N64 / "src").rglob("*"))
    if path.suffix in (".c", ".cpp", ".h", ".inc")
}
# main() and the sections compiled into it.
MAIN = [N64 / "src/runtime/main.c", *sorted((N64 / "src/runtime/loop").iterdir())]
TABLE = startup.TABLE
VARIABLES = [(variable, value) for _, _, variable, value in TABLE if variable]


def initialiser(name):
    """Return (defining file, initialiser text) of one file-scope variable."""
    in_file, _, variable = name.rpartition(":")
    found = []
    for path, text in SOURCES.items():
        if in_file and path.name != in_file:
            continue
        for declaration in re.findall(
            r"^(?:static )?(?:bool|unsigned) ([^;(]*(?:\([^;]*)?);", text, re.M
        ):
            # Split declarators at commas outside parentheses and braces.
            for declarator in re.split(r",(?![^({\[]*[)}\]])", declaration):
                match = re.fullmatch(rf"\s*{variable}(\[\w+\])?\s*(?:=(.*))?", declarator, re.S)
                if match:
                    found.append(
                        (path, re.sub(r"^\{\[\w+\]=(.*)\}$", r"\1", (match[2] or "0").strip()))
                    )
    assert len(found) == 1, f"{name}: expected one definition, found {found}"
    return found[0]


ENUMS = {}
for _text in SOURCES.values():
    for _body in re.findall(r"\benum\b[^{;]*\{([^}]*)\}", _text):
        for _name in re.findall(r"(?:^|,)\s*(\w+)", _body):
            ENUMS.setdefault(_name, _body)


def constants(expressions):
    """Return the enum definitions the expressions need, dependencies first."""
    seen, definitions = set(), []

    def need(text):
        for body in (ENUMS[word] for word in re.findall(r"\w+", text) if word in ENUMS):
            if body not in seen:
                seen.add(body)
                need(body)
                definitions.append(f"enum {{{body}}};\n")

    for expression in expressions:
        need(expression)
    return "".join(definitions)


class StartupValues(unittest.TestCase):
    def test_initialisers(self):
        expressions = {name: initialiser(name)[1] for name, _ in VARIABLES}
        with tempfile.TemporaryDirectory() as folder:
            source, binary = Path(folder) / "values.c", Path(folder) / "values"
            source.write_text(
                "#include <stdbool.h>\n#include <stdio.h>\n"
                + constants(expressions.values())
                + "int main(void) {\n"
                + "".join(
                    f'    printf("%u\\n", (unsigned)({text}));\n' for text in expressions.values()
                )
                + "}\n"
            )
            subprocess.run(["cc", "-std=gnu11", "-o", binary, source], check=True)
            printed = subprocess.run(
                [binary], check=True, capture_output=True, text=True
            ).stdout.split()
        self.assertEqual(dict(zip(expressions, map(int, printed), strict=True)), dict(VARIABLES))

    def test_main_does_not_set_renderer_values(self):
        for name, _ in VARIABLES:
            path, _ = initialiser(name)
            if path not in MAIN and ":" not in name:
                for source in MAIN:
                    self.assertNotRegex(SOURCES[source], rf"\b{name}\s*[|&^]?=[^=]", name)

    def test_main_sets_blood(self):
        # An initialiser moves this out of zeroed memory, which made heavy-blood
        # scenes slower in Ares, so the startup code sets it.
        main = "".join(SOURCES[source] for source in MAIN)
        self.assertEqual(re.findall(r"ki_n64_blood_mode\((\w+)\)", main), ["1"])

    def test_table_is_unambiguous(self):
        for column in (0, 1):
            names = [row[column] for row in TABLE]
            self.assertEqual(len(names), len(set(names)))
        driver = (N64 / "tests/runtime/startup-values/session_driver.h").read_text()
        self.assertEqual(re.findall(r"^ *V\((.*)\) *\\?$", driver, re.M), [row[1] for row in TABLE])

    def test_running_game_report(self):
        values = [f"STARTUP_VALUE {row[3]} {row[1]}" for row in TABLE]
        flat = "flat=1 raw=0 refused=1 half=3 pipeline=1 nearest=1 command=6"
        other = "flat=0 raw=1 refused=0 half=0 pipeline=0 nearest=0 command=0"
        log = [
            "STARTUP_RAW requested=1 menu=1 refused=0 heap_free=41336",
            "STARTUP_AT boot",
            *values,
            "BG_OPTION_REFUSED option=2 value=1 bytes=32896 actual=0 epoch=2",
            "STAGE_RAW_ACTIVE calls=1 pieces=66 bytes=5296 fallback=0 resident=4",
        ]
        for arena in startup.ARENAS:
            log += [
                f"STARTUP_DRAWN arena={arena} {flat if arena in startup.FLAT else other}",
                f"STARTUP_AT arena{arena}",
                *values,
            ]
        self.assertEqual(startup.differences(log), [])
        changed = {
            "STARTUP_VALUE 231 ki_n64_canyon_layers": "STARTUP_VALUE 103 ki_n64_canyon_layers",
            f"STARTUP_DRAWN arena=13 {flat}": f"STARTUP_DRAWN arena=13 {flat.replace('raw=0', 'raw=1')}",
            log[0]: log[0].replace("requested=1", "requested=0"),
        }
        for old, new in changed.items():
            self.assertTrue(
                startup.differences([new if line == old else line for line in log]), old
            )
        for missing in ("BG_OPTION_REFUSED", "STAGE_RAW_ACTIVE", "STARTUP_AT arena12", values[0]):
            self.assertTrue(
                startup.differences([line for line in log if not line.startswith(missing)]), missing
            )


if __name__ == "__main__":
    unittest.main()
