#!/usr/bin/env python3
"""Check the binary comparison without building the game."""

import contextlib
import io
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/verify"))
import builds  # noqa: E402
import compare  # noqa: E402
import neutral_cc  # noqa: E402
import refactor  # noqa: E402

COMPILER = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")


def result(artifacts, objects=None):
    return {"artifacts": artifacts, "objects": objects or {}}


class Report(unittest.TestCase):
    def test_equal_results_are_the_same(self):
        verdict, lines = compare.compare({"game": result({"a": "1"})}, {"game": result({"a": "1"})})
        self.assertEqual(verdict, compare.SAME)
        self.assertEqual(lines, ["game          1 compared  SAME"])

    def test_a_changed_artifact_names_the_objects_behind_it(self):
        verdict, lines = compare.compare(
            {"game": result({"rom": "1", "elf": "2"}, {"main.o": "1", "game.o": "2"})},
            {"game": result({"rom": "9", "elf": "2"}, {"main.o": "8", "game.o": "2"})},
        )
        self.assertEqual(verdict, compare.DIFFERENT)
        self.assertEqual(lines[1:], ["    rom: 1 -> 9", "    objects that differ: main.o"])

    def test_added_and_removed_artifacts_are_differences(self):
        verdict, lines = compare.compare(
            {"components": result({"old": "1"})}, {"components": result({"new": "1"})}
        )
        self.assertEqual(verdict, compare.DIFFERENT)
        self.assertEqual(lines[1:], ["    new: only in head", "    old: only in base"])

    def test_one_different_part_decides_the_verdict(self):
        base = {"game": result({"a": "1"}), "macos": result({"b": "1"})}
        head = {"game": result({"a": "2"}), "macos": result({"b": "1"})}
        verdict, lines = compare.compare(base, head)
        self.assertEqual(verdict, compare.DIFFERENT)
        self.assertIn("macos         1 compared  SAME", lines)

    def test_objects_alone_do_not_change_the_verdict(self):
        verdict, _ = compare.compare(
            {"macos": result({"text": "1"}, {"a.o": "1"})},
            {"macos": result({"text": "1"}, {"a.o": "2"})},
        )
        self.assertEqual(verdict, compare.SAME)

    def test_empty_or_unmatched_results_have_no_verdict(self):
        for base, head in (
            ({}, {}),
            ({"game": result({})}, {"game": result({})}),
            ({"game": result({"a": "1"})}, {"macos": result({"a": "1"})}),
        ):
            with self.subTest(base=base), self.assertRaises(compare.CannotCompare):
                compare.compare(base, head)

    def test_a_profile_that_builds_the_normal_game_has_no_verdict(self):
        results = {
            "game": result({"game.stripped": "1"}),
            "profiles": result({"N64_OLD/game.stripped": "1"}),
        }
        with self.assertRaises(compare.CannotCompare):
            compare.compare(results, results)


class StageCatalog(unittest.TestCase):
    def test_macos_generates_catalog_without_ki2(self):
        with tempfile.TemporaryDirectory() as tmp:
            builder = mock.Mock(source=Path(tmp))
            packager = builder.source / "tools/build/package_stage_pack.py"
            packager.parent.mkdir(parents=True)
            packager.touch()
            with mock.patch.object(builds, "find_input", return_value=None):
                builds.Builder.stage_catalog(builder)
            builder.run.assert_called_once_with(
                "macos",
                sys.executable,
                "tools/build/package_stage_pack.py",
                "--catalog",
                "build/generated/ki2_stage_pack.h",
            )
            self.assertFalse((builder.source / builds.STAGE_PACK / "assets").exists())


class FakeBuilder:
    def __init__(self, hashes):
        self.hashes, self.built = hashes, []

    def build(self, part):
        self.built.append(part)
        return result({part: self.hashes[part]}), 1.0


class Command(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.cache = Path(temporary.name)
        self.builders = {}

    def run_command(self, hashes, *arguments):
        self.builders = {label: FakeBuilder(values) for label, values in hashes.items()}

        def git(*command):
            return {"rev-parse": command[-1].partition("^")[0], "status": ""}[command[0]]

        output = io.StringIO()
        with (
            mock.patch.object(
                builds, "Builder", lambda commit, work, *rest: self.builders[work.name]
            ),
            mock.patch.object(builds, "git", git),
            mock.patch.object(builds, "build_settings", dict),
            mock.patch.object(refactor, "tool_versions", lambda settings: []),
            contextlib.redirect_stdout(output),
            contextlib.redirect_stderr(output),
        ):
            status = refactor.main(
                [
                    "--base",
                    "base",
                    "--head",
                    "head",
                    "--parts",
                    "game",
                    "--cache",
                    str(self.cache),
                    *arguments,
                ]
            )
        return status, output.getvalue()

    def test_exit_status_follows_the_verdict(self):
        self.assertEqual(self.run_command({"base": {"game": "1"}, "head": {"game": "1"}})[0], 0)
        self.assertEqual(self.run_command({"base": {"game": "1"}, "head": {"game": "2"}})[0], 1)

    def test_a_failed_build_is_not_a_verdict(self):
        with mock.patch.object(FakeBuilder, "build", side_effect=builds.BuildFailed("broken")):
            status, output = self.run_command({"base": {}, "head": {}}, "--rebuild")
        self.assertEqual(status, 2)
        self.assertIn("NO VERDICT: broken", output)

    def test_only_the_base_comes_from_the_cache(self):
        hashes = {"base": {"game": "1"}, "head": {"game": "1"}}
        self.run_command(hashes)
        self.assertEqual(self.builders["base"].built, ["game"])
        _, output = self.run_command(hashes)
        self.assertEqual(self.builders["base"].built, [])
        self.assertEqual(self.builders["head"].built, ["game"])
        self.assertIn("base base game: cached", output)

    def test_rebuild_and_a_different_mode_do_not_use_the_cache(self):
        hashes = {"base": {"game": "1"}, "head": {"game": "1"}}
        for option in ("--rebuild", "--renames"):
            self.run_command(hashes)
            with self.subTest(option=option):
                self.run_command(hashes, option)
                self.assertEqual(self.builders["base"].built, ["game"])

    def test_a_damaged_cache_entry_is_rebuilt(self):
        hashes = {"base": {"game": "1"}, "head": {"game": "1"}}
        self.run_command(hashes)
        for path in self.cache.iterdir():
            path.write_text("{")
        self.assertEqual(self.run_command(hashes)[0], 0)
        self.assertEqual(self.builders["base"].built, ["game"])


class BuildSupport(unittest.TestCase):
    def test_environment_drops_settings_that_change_a_build(self):
        outer = {
            "PATH": "/bin",
            "MAKEFLAGS": "-n",
            "CFLAGS": "-O0",
            "N64_AI_TRACE": "1",
            "OUT": "x",
        }
        with mock.patch.dict(builds.os.environ, outer, clear=True):
            self.assertEqual(
                builds.build_environment({"N64_SDK_ROOT": "/sdk"}),
                {"PATH": "/bin", "N64_SDK_ROOT": "/sdk"},
            )

    def test_failure_excerpt_shows_the_cause(self):
        log = "fine\n" * 50 + "a.c:1: error: bad\nnote\nmake: *** [a.o] Error 1\nafter\n"
        excerpt = builds.failure_excerpt(log)
        self.assertIn("a.c:1: error: bad", excerpt)
        self.assertTrue(excerpt.endswith("make: *** [a.o] Error 1"))

    def executable(self, code, identifier):
        section = struct.pack(
            "<16s16s2Q8I", b"__text", b"__TEXT", 0x1000, len(code), 208, 0, 0, 0, 0, 0, 0, 0
        )
        segment = struct.pack("<2I16s4Q4I", 0x19, 152, b"__TEXT", 0, 0, 0, 0, 0, 0, 1, 0)
        uuid = struct.pack("<2I16s", 0x1B, 24, identifier)
        header = struct.pack("<8I", 0xFEEDFACF, 0, 0, 2, 2, 176, 0, 0)
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "program"
            path.write_bytes(header + segment + section + uuid + code)
            return builds.macho_sections(path)

    def test_executable_comparison_covers_code_but_not_the_build_identifier(self):
        base = self.executable(b"code", b"one")
        self.assertEqual(list(base), ["__TEXT,__text"])
        self.assertEqual(self.executable(b"code", b"two"), base)
        self.assertNotEqual(self.executable(b"cope", b"one"), base)


class CompilerFlags(unittest.TestCase):
    def test_gcc_keeps_debug_information_because_it_affects_n64_code(self):
        self.assertNotIn("-g0", neutral_cc.neutral_flags(["mips64-elf-gcc", "-c"], ".c"))
        self.assertIn("-g0", neutral_cc.neutral_flags(["xcrun", "clang", "-c"], ".c"))

    def test_only_clang_cpp_keeps_line_numbers(self):
        for command, language, fixed in (
            (["xcrun", "clang"], ".cpp", False),
            (["xcrun", "clang"], ".m", True),
            (["mips64-elf-g++"], ".cpp", True),
        ):
            with self.subTest(command=command, language=language):
                flags = neutral_cc.neutral_flags(command, language)
                self.assertEqual(neutral_cc.NEUTRAL_LINE in flags, fixed)

    def test_links_and_assembly_run_unchanged(self):
        self.assertIsNone(neutral_cc.source_language(["main.c", "-o", "main"]))
        self.assertIsNone(neutral_cc.source_language(["-c", "rsp.S", "-o", "rsp.o"]))
        self.assertEqual(neutral_cc.source_language(["-c", "main.c", "-o", "main.o"]), ".c")


class AssertionText(unittest.TestCase):
    def test_only_text_is_replaced(self):
        mask = neutral_cc.mask_assertion_text
        self.assertEqual(
            mask('(old < 4) ? (void)0 : __assert_func ("f", 1, __func__, "old < 4")'),
            '(old < 4) ? (void)0 : __assert_func ("f", 1,"x","x")',
        )
        self.assertEqual(
            mask('debug_assert_func_f("f", 1, __func__, "a(b, \\"c\\")", "left %d", g(1, 2));'),
            'debug_assert_func_f("f", 1,"x","x", "left %d", g(1, 2));',
        )
        self.assertEqual(
            mask('__assert_rtn(__func__, "f", 1, "a" "b")'), '__assert_rtn("x", "f", 1,"x")'
        )

    def test_other_code_is_kept(self):
        for source in (
            "void __assert_func(const char *, int, const char *, const char *);",
            '__assert_func("f", 1, name, text());',
            'print("__assert_func(1, 2, __func__, 4)");',
            'other("f", 1, __func__, "x"); int __assert_func; char c = \'\\\'\';',
            'x = R"(__assert_func("f", 1, __func__, "y"))"; __assert_rtn;',
            '__assert_func("f", 1, __func__, "unclosed"',
        ):
            with self.subTest(source=source):
                self.assertEqual(neutral_cc.mask_assertion_text(source), source)


@unittest.skipUnless(COMPILER and sys.platform != "win32", "needs a C compiler")
class NeutralCompiler(unittest.TestCase):
    """Compile small files with the host compiler and compare the code."""

    HANDLER = (
        "void __assert_func(const char *, int, const char *, const char *);\n"
        "#define assert(e) ((e) ? (void)0 : __assert_func(__FILE__, __LINE__, __func__, #e))\n"
    )

    def compile(self, source, *options, name="file.c"):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / name).write_text(self.HANDLER + source)
            subprocess.run(
                [
                    sys.executable,
                    str(ROOT / "tools/verify/neutral_cc.py"),
                    *options,
                    COMPILER,
                    "-O1",
                    "-MMD",
                    "-MP",
                    "-S",
                    "-c",
                    name,
                    "-o",
                    "file.s",
                ],
                cwd=folder,
                check=True,
                stderr=subprocess.DEVNULL,
            )
            assembly = (Path(folder) / "file.s").read_text()
        return [line for line in assembly.splitlines() if not line.lstrip().startswith(".file")]

    def test_layout_and_file_name_do_not_matter(self):
        source = "int check(int value) {\n assert(value < 4);\n return value; }\n"
        moved = "/* Comment. */\n\n" + source.replace("\n", " ")
        self.assertEqual(self.compile(source), self.compile(moved, name="moved.c"))

    def test_assertion_text_matters_unless_ignored(self):
        source = (
            "struct S { int old; }; int check(struct S *s) { assert(s->old < 4); return s->old; }"
        )
        renamed = source.replace("old", "better")
        self.assertNotEqual(self.compile(source), self.compile(renamed))
        self.assertEqual(self.compile(source, "--renames"), self.compile(renamed, "--renames"))

    def test_a_real_change_is_found_while_ignoring_text(self):
        source = "int check(int v) { assert(v < 4); return v + 1; }"
        base = self.compile(source, "--renames")
        for old, new in (("v + 1", "v + 2"), ("v < 4", "v < 5"), ("assert(v < 4);", "")):
            with self.subTest(new=new):
                self.assertNotEqual(base, self.compile(source.replace(old, new), "--renames"))


if __name__ == "__main__":
    unittest.main()
