#!/usr/bin/env python3
"""Source-exact descriptor retention, with private generation and no app build.

This checks data presence only. It neither activates hints nor establishes CPU
behavior, native RNG/Count equivalence or move execution coverage.
"""

import sys

sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parents[2] / "tools"))
from core_paths import core_path
import contextlib
import hashlib
import importlib.util
import io
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
# Snapshots built from the ROM and disk image (gmake arcade-ram): RAM in a fight,
# and RAM before any fight.
RAM = ROOT / "build/arcade/ram/main.bin"
FRESH = ROOT / "build/arcade/ram/selection.bin"
RAM_SHA = "a5c7a77198214f02e4944a03624d63a8cf86adcf7b889d8ffdb2a511bb068b2e"
# Earlier generated header with its action_defs body removed. Pins every other
# section independently, including original script banks and table formatting.
OTHER_SECTIONS_SHA = "2ad888d4def8deeb5a8c13e295eccfbf3d382737001135920bdf0071bf67a396"
CHARACTERS = (2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11)
COUNTS = (83, 108, 87, 114, 98, 105, 94, 94, 107, 117, 41)
DESCRIPTORS = re.compile(
    r"(static const KiActionDef action_defs\[11\]\[117\]=\{)(.*?)(\n\};)", re.S
)


def load_tool(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def generated_rows(header):
    banks = re.findall(r"\{\n(.*?)\n\},", DESCRIPTORS.search(header)[2], re.S)
    return [
        [
            tuple(int(value, 0) for value in row.split(","))
            for row in re.findall(r"\{([^{}]+)\}", bank)
        ]
        for bank in banks
    ]


def original_rows(raw):
    """Use original roots and table boundaries, not generated counts/offsets."""

    def word(offset):
        return struct.unpack_from("<I", raw, offset)[0] - 0x88000000

    rows, addresses = [], []
    for character in CHARACTERS:
        start = word(0x33AE0 + character * 4)
        end = word(0x33B0C + character * 4)
        movement = word(0x33AB4 + character * 4)
        if start < movement < end:
            end = movement
        assert end > start and (end - start) % 8 == 0
        rows.append([raw[address : address + 8] for address in range(start, end, 8)])
        addresses.extend(range(start, end, 8))
    assert tuple(map(len, rows)) == COUNTS
    return rows, addresses


class CombatDescriptorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.original = RAM.read_bytes()
        cls.fresh = FRESH.read_bytes()
        assert hashlib.sha256(cls.original).hexdigest() == RAM_SHA
        temporary = tempfile.TemporaryDirectory(prefix="ki-descriptors-")
        cls.addClassCleanup(temporary.cleanup)
        cls.output = Path(temporary.name).resolve()
        cls.canonical = ROOT / "build/generated/combat_data.h"
        cls.canonical_before = hashlib.sha256(cls.canonical.read_bytes()).hexdigest()
        cls.extractor = load_tool(
            "combat_descriptor_extractor", ROOT / "tools/assets/extract_combat.py"
        )
        cls.header, cls.identity = cls.generate(cls.output / "ready", RAM)
        cls.ready = cls.output / "ready/build/generated/combat_data.h"
        (cls.output / "generation.json").write_text(
            json.dumps(
                {
                    **cls.identity,
                    "header_sha256": hashlib.sha256(cls.ready.read_bytes()).hexdigest(),
                    "extractor_sha256": hashlib.sha256(
                        (ROOT / "tools/assets/extract_combat.py").read_bytes()
                    ).hexdigest(),
                    "descriptor_records": 1048,
                    "descriptor_source_bytes": 8384,
                    "scope": "Data retention only; no hints, RNG or gameplay activation.",
                },
                indent=2,
            )
            + "\n"
        )

    @classmethod
    def generate(cls, root, ram):
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            cls.extractor.main(ram, root / "build/generated/combat_data.h")
        return (root / "build/generated/combat_data.h").read_text(), json.loads(output.getvalue())

    @classmethod
    def tearDownClass(cls):
        # Tests must never regenerate the canonical bank used by another session.
        assert hashlib.sha256(cls.canonical.read_bytes()).hexdigest() == cls.canonical_before

    def assert_descriptors(self, header, raw):
        original, _ = original_rows(raw)
        generated = generated_rows(header)
        self.assertEqual(tuple(map(len, generated)), COUNTS)
        rebuilt = []
        for bank, source in zip(generated, original):
            for values, expected in zip(bank, source):
                self.assertEqual(len(values), 5)
                script, group, flags, combo, category = values
                self.assertEqual(
                    (script, group, flags, combo),
                    (int.from_bytes(expected[:4], "little"), expected[4], expected[6], expected[7]),
                )
                rebuilt.append(struct.pack("<IBBBB", script, group, category, flags, combo))
                self.assertEqual(rebuilt[-1], expected)
        self.assertEqual(sum(map(len, rebuilt)), 8384)
        return b"".join(rebuilt)

    def test_all_original_and_fresh_descriptors_and_unchanged_sections(self):
        self.assertEqual(self.identity["source"], str(RAM))
        self.assertEqual(self.identity["sha256"], RAM_SHA)
        self.assert_descriptors(self.header, self.original)
        self.assert_descriptors(self.header, self.fresh)
        other = DESCRIPTORS.sub(lambda match: match[1] + match[3], self.header)
        # Later source owners added three tables. Verify their bytes separately
        # so the older checksum still pins exactly the sections it covered.
        tables = {
            "static const uint32_t script_shared_base = 0x88034e50u;\n"
            r"static const unsigned char script_shared\[\] = \{\n([0-9,\n]+)\};\n": list(
                self.original[0x34E50:0x34F3C]
            ),
            r"static const unsigned char knockdown_responses\[11\]=\{([0-9,]+)\};\n": [
                self.original[0x34657 + character] for character in CHARACTERS
            ],
            r"/\* Source \[0x88033c9c,0x88033cc8\): eleven crouch root words\. \*/\n"
            r"static const uint32_t crouch_pose_roots\[11\]=\{([0-9a-fxu,]+)\};\n": list(
                struct.unpack_from("<11I", self.original, 0x33C9C)
            ),
        }
        for pattern, expected in tables.items():
            match = re.search(pattern, other)
            self.assertIsNotNone(match, pattern)
            numbers = match[1].replace("\n", "").rstrip(",").split(",")
            self.assertEqual([int(number.rstrip("u"), 0) for number in numbers], expected)
            other = other[: match.start()] + other[match.end() :]
        self.assertEqual(hashlib.sha256(other.encode()).hexdigest(), OTHER_SECTIONS_SHA)

    def test_every_raw_category_byte_is_retained_without_interpretation(self):
        # Synthetic width check only: one extraction retains all256 possible
        # bytes, including values source6448 would reject as action hints.
        changed = bytearray(self.original)
        _, addresses = original_rows(changed)
        for category, address in enumerate(addresses[:256]):
            changed[address + 5] = category
        with tempfile.TemporaryDirectory(dir=self.output, prefix="width-") as temporary:
            directory = Path(temporary)
            source = directory / "synthetic-category-width.bin"
            source.write_bytes(changed)
            header, _ = self.generate(directory, source)
            self.assert_descriptors(header, changed)
            self.assertEqual(
                [row[4] for bank in generated_rows(header) for row in bank][:256], list(range(256))
            )

    def test_actual_private_type_compiles_and_emits_original_eight_byte_rows(self):
        compiler = shutil.which("clang") or shutil.which("cc")
        self.assertIsNotNone(compiler, "A C compiler is required")
        # Reuse the actual private production declaration, not a test replica.
        declaration = re.search(
            r"typedef struct \{[^}]*\} KiActionDef;", (core_path(ROOT, "combat.c")).read_text()
        )[0]
        names = re.findall(r"^static const[^\n=]*?\b(\w+)\s*(?:\[|=)", self.header, re.M)
        with tempfile.TemporaryDirectory(dir=self.output, prefix="c11-") as temporary:
            directory = Path(temporary)
            source = directory / "descriptor.c"
            source.write_text(
                "#include <stdint.h>\n#include <stdio.h>\n"
                + declaration
                + '\n#include "combat_data.h"\nint main(void){\n'
                + "".join(" (void)sizeof(" + name + ");\n" for name in names)
                + " for(unsigned c=0;c<11;++c){\n"
                "  for(unsigned a=0;a<action_counts[c];++a){\n"
                "  const KiActionDef*d=&action_defs[c][a];\n"
                "  uint8_t b[8]={(uint8_t)d->script,(uint8_t)(d->script>>8),\n"
                "   (uint8_t)(d->script>>16),(uint8_t)(d->script>>24),(uint8_t)d->group,\n"
                "   d->hint_category,(uint8_t)d->flags,(uint8_t)d->combo};\n"
                "  if(fwrite(b,1,sizeof b,stdout)!=sizeof b)return 1;\n"
                "  }\n }\n return 0;\n}\n"
            )
            executable = directory / "descriptor"
            built = subprocess.run(
                [
                    compiler,
                    "-std=c11",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-pedantic",
                    "-Wconversion",
                    "-I" + str(self.ready.parent),
                    str(source),
                    "-o",
                    str(executable),
                ],
                capture_output=True,
            )
            self.assertEqual(built.returncode, 0, built.stderr.decode())
            result = subprocess.run([str(executable)], capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr.decode())
            original, _ = original_rows(self.original)
            self.assertEqual(result.stdout, b"".join(row for bank in original for row in bank))

    def test_native_inventory_checks_category_and_rejects_dropped_byte5_mutant(self):
        # native_summary resolves its root from __file__; supply a private copy
        # of its existing inputs rather than replacing the canonical header.
        sys.path.insert(0, str(ROOT / "tools/assets"))
        try:
            inventory = load_tool(
                "combat_descriptor_inventory", ROOT / "tools/assets/inventory_character.py"
            )
            commands = load_tool(
                "combat_descriptor_commands", ROOT / "tools/assets/extract_commands.py"
            )
        finally:
            sys.path.pop(0)
        with tempfile.TemporaryDirectory(dir=self.output, prefix="inventory-") as temporary:
            directory = Path(temporary)
            (directory / "tools/assets").mkdir(parents=True)
            for name in ("inventory_character.py", "extract_commands.py"):
                shutil.copy2(ROOT / "tools/assets" / name, directory / "tools/assets" / name)
            inventory.__file__ = str(directory / "tools/assets/inventory_character.py")
            generated = directory / "build/generated"
            generated.mkdir(parents=True)
            (generated / "command_data.h").write_bytes(
                commands.header(commands.extract(commands.Image(self.original)), RAM_SHA)
            )
            bank = generated / "combat_data.h"
            bank.write_text(self.header)
            report = directory / "accepted.json"
            with contextlib.redirect_stdout(io.StringIO()):
                inventory.native_summary(RAM, report)
            accepted = json.loads(report.read_text())
            self.assertTrue(accepted["passed"])
            self.assertEqual(sum(row["action_records"] for row in accepted["characters"]), 1048)
            (self.output / "private-native-summary.json").write_bytes(report.read_bytes())
            # Preserve all legacy fields; deliberately discard only source byte5.
            match = DESCRIPTORS.search(self.header)
            body = re.sub(
                r"\{([^{}]+)\}", lambda row: "{" + ",".join(row[1].split(",")[:4]) + ",0}", match[2]
            )
            bank.write_text(self.header[: match.start(2)] + body + self.header[match.end(2) :])
            with self.assertRaisesRegex(AssertionError, "Action descriptors differ"):
                inventory.native_summary(RAM, directory / "mutant.json")
            self.assertFalse((directory / "mutant.json").exists())
            (self.output / "mutant.json").write_text(
                json.dumps(
                    {
                        "mutation": "Replace every descriptor category byte5 with0; preserve legacy fields",
                        "rejected": True,
                        "diagnostic": "Action descriptors differ",
                        "mutant_header_sha256": hashlib.sha256(bank.read_bytes()).hexdigest(),
                    },
                    indent=2,
                )
                + "\n"
            )


if __name__ == "__main__":
    unittest.main()
