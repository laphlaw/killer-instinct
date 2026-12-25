#!/usr/bin/env python3
"""Check how the conditional-compilation inventory counts and classifies directives."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from audit_conditionals import COMPILER, ROOT, SUFFIXES, check, inventory, scan

N64_FLAG = re.compile(r"^(N64|KI_N64_\w+|_*[Mm][Ii][Pp][Ss]_*|_R4300)$")
# Entries are "path: condition", each with the reason it cannot be a policy header.
N64_CONDITIONALS_ALLOWED = set()
PLATFORM_INCLUDES_ALLOWED = set()


class AuditConditionals(unittest.TestCase):
    def scan(self, text, name="file.c"):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / name
            path.write_text(text)
            return scan(path)

    def test_counts_only_opening_and_alternative_directives(self):
        found = self.scan("#if KI_A\n#elif KI_B\n#else\n#endif\n")
        self.assertEqual(
            [(row["line"], row["kind"], row["flags"]) for row in found],
            [(1, "if", ["KI_A"]), (2, "elif", ["KI_B"])],
        )

    def test_separates_guards_defaults_and_compiler_conditions(self):
        found = self.scan(
            "#ifndef KI_FILE_H\n#define KI_FILE_H\n"
            "#ifndef KI_SLOTS\n#define KI_SLOTS 4\n#endif\n"
            "#ifdef __cplusplus\n#endif\n#if defined(N64)\n#endif\n"
            "#if defined(N64) && KI_FEATURE\n#endif\n#if 0\n#endif\n#endif\n"
        )
        self.assertEqual(
            [row["category"] for row in found],
            ["include-guard", "default", "compiler", "compiler", "variant", "constant"],
        )

    def test_ignores_comments_and_joins_continuations(self):
        found = self.scan("/* #if KI_OLD\n#endif */\n#if KI_A && \\\n    KI_B /* why */\n#endif\n")
        self.assertEqual([(row["line"], row["flags"]) for row in found], [(3, ["KI_A", "KI_B"])])

    def test_reads_added_lines_of_patches(self):
        found = self.scan(
            "--- a\n+++ b\n+#if KI_NEW\n-#if KI_OLD\n #if KI_CONTEXT\n+#endif\n", "x.patch"
        )
        self.assertEqual([row["flags"] for row in found], [["KI_NEW"]])

    def test_inventory_maps_flags_to_files(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "a.c").write_text("#if KI_A\n#endif\n")
            (root / "b.h").write_text("#if defined(N64) && KI_A\n#endif\n")
            (root / "note.txt").write_text("#if KI_A\n")
            files, tested, categories = inventory(root)
        self.assertEqual(sorted(files), ["a.c", "b.h"])
        self.assertEqual(tested, {"KI_A": ["a.c", "b.h"]})
        self.assertEqual(categories["variant"], 2)

    def test_policy_rejects_new_guards_and_stale_entries(self):
        files = {"runtime/main.c": self.scan("#if KI_DEBUG_NEW\n#endif\n#ifdef N64\n#endif\n")}
        self.assertEqual(len(check(files, [])), 1)
        self.assertIn("runtime/main.c:1: #if KI_DEBUG_NEW", check(files, [])[0])
        allow = dict(flags=["KI_DEBUG_NEW"], paths=["runtime/*"], reason="test")
        self.assertEqual(check(files, [allow]), [])
        self.assertEqual(len(check(files, [dict(allow, paths=["audio/*"])])), 3)
        self.assertEqual(len(check(files, [dict(allow, flags=["KI_DEBUG_NEW", "KI_GONE"])])), 1)

    def test_game_enables_effect_options(self):
        text = (ROOT / "platform/n64/mk/profiles/game.mk").read_text().replace("\\\n", " ")
        self.assertIn(
            "KI_EFFECT_OPTIONS=1", re.search(r"^GAME_C_FEATURES := (.*)$", text, re.M)[1].split()
        )

    def test_shared_code_tests_only_flags_that_are_set(self):
        # An undefined flag counts as 0, so a misspelled one would disable its code silently.
        tested = {
            flag: path.relative_to(ROOT).as_posix()
            for folder in ("core", "runtime")
            for path in sorted((ROOT / folder).rglob("*"))
            if path.suffix in SUFFIXES and path.is_file()
            for item in scan(path)
            if item["category"] == "variant"
            for flag in item["flags"]
            if not COMPILER.match(flag)
        }
        names = subprocess.run(
            [
                "git",
                "ls-files",
                "--",
                *(f"*{suffix}" for suffix in SUFFIXES),
                "*.mk",
                "*Makefile",
                "*.py",
                "*.m",
            ],
            cwd=ROOT,
            check=True,
            text=True,
            capture_output=True,
        ).stdout.split("\n")
        sources = "\n".join(
            (ROOT / name).read_text(errors="replace")
            for name in names
            if name and (ROOT / name).is_file()
        )
        known = set(re.findall(r"-D\s*(KI_\w+)|\b(KI_\w+)=(?!=)|#\s*define\s+(KI_\w+)", sources))
        known = {flag for groups in known for flag in groups if flag}
        self.assertGreater(len(tested), 5)
        self.assertEqual({flag: path for flag, path in tested.items() if flag not in known}, {})

    def test_shared_code_has_no_n64_conditional(self):
        # Use a header in src/policy instead; see docs/code-layout.md.
        found = {
            f"{path.relative_to(ROOT).as_posix()}: {item['text']}"
            for folder in ("core", "runtime")
            for path in sorted((ROOT / folder).rglob("*"))
            if path.suffix in SUFFIXES and path.is_file()
            for item in scan(path)
            if any(N64_FLAG.match(flag) for flag in item["flags"])
        }
        self.assertEqual(found, N64_CONDITIONALS_ALLOWED)

    def test_detects_n64_conditionals(self):
        for line in ("#ifdef N64", "#if defined(N64) && KI_A", "#if KI_N64_A", "#ifndef __mips__"):
            (item,) = self.scan(line + "\n#endif\n")
            self.assertTrue(any(N64_FLAG.match(flag) for flag in item["flags"]), line)
        (item,) = self.scan("#if KI_N640 && __BYTE_ORDER__\n#endif\n")
        self.assertFalse(any(N64_FLAG.match(flag) for flag in item["flags"]))

    def test_shared_code_includes_no_platform_file(self):
        found = {
            (path.relative_to(ROOT).as_posix(), name)
            for folder in ("core", "runtime")
            for path in sorted((ROOT / folder).rglob("*"))
            if path.suffix in SUFFIXES and path.is_file()
            for name in re.findall(r'#\s*include\s*["<](platform/[^">]+)', path.read_text())
        }
        self.assertEqual(found, PLATFORM_INCLUDES_ALLOWED)

    def test_policy_headers_replace_shared_files(self):
        policy = ROOT / "platform/n64/src/policy"
        names = {
            path.relative_to(policy).as_posix().partition("/")[::2]
            for path in policy.rglob("*")
            if path.is_file()
        }
        self.assertTrue(names)
        self.assertEqual({folder for folder, _ in names}, {"common", "game"})
        self.assertEqual({name for _, name in names if not (ROOT / name).is_file()}, set())
        # The folders must come before the repository root to take effect.
        playable = (ROOT / "platform/n64/mk/playable.mk").read_text()
        self.assertIn("$(addprefix $(N64)/src/policy/,game common) $(ROOT) ", playable)
        components = (ROOT / "platform/n64/Makefile").read_text()
        self.assertEqual(components.count("-I$(ROOT) "), 2)
        self.assertEqual(components.count("-I$(ROOT)/platform/n64/src/policy/common -I$(ROOT) "), 2)

    def test_profiles_define_only_tested_flags(self):
        makefiles = "".join(
            path.read_text() for path in (ROOT / "platform/n64/mk/profiles").glob("*.mk")
        )
        flags = set(re.findall(r"\b(KI_\w+)=", makefiles)) | set(
            re.findall(r"-D(KI_\w+)", makefiles)
        )
        sources = "\n".join(
            path.read_text(errors="replace")
            for folder in ("platform/n64", "core", "runtime", "third_party/dcs")
            for path in (ROOT / folder).rglob("*")
            if path.suffix in (".c", ".cpp", ".h", ".inc", ".S", ".patch") and path.is_file()
        )
        self.assertGreater(len(flags), 20)
        self.assertEqual(
            [flag for flag in sorted(flags) if not re.search(rf"\b{flag}\b", sources)], []
        )


if __name__ == "__main__":
    unittest.main()
