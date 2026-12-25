#!/usr/bin/env python3
"""Check the Python syntax comparison against small Git repositories."""

import contextlib
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/verify"))
import python_syntax

SOURCE = 'def f(a,b):\n  """One.\n\n  Two."""\n  return a+b # sum\n' + "value=1\n" * 20
FORMATTED = (
    'def f(a, b):\n    """One.\n\n    Two.\n    """\n    # Sum.\n    return (a + b)\n\n\n'
    + "value = 1\n" * 20
)


class PythonSyntax(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.addCleanup(os.chdir, Path.cwd())
        os.chdir(temporary.name)
        # A Git hook or rebase --exec sets these, and they would point at the real repository.
        for name in [name for name in os.environ if name.startswith("GIT_")]:
            self.addCleanup(os.environ.__setitem__, name, os.environ.pop(name))
        self.git("init", "--quiet")

    def git(self, *arguments):
        subprocess.run(
            [
                "git",
                "-c",
                "user.name=Test",
                "-c",
                "user.email=test@example.invalid",
                "-c",
                "commit.gpgsign=false",
                "-c",
                "core.autocrlf=false",
                *arguments,
            ],
            check=True,
            stdout=subprocess.DEVNULL,
        )

    def commit(self, files):
        self.git("rm", "-r", "--quiet", "--ignore-unmatch", ".")
        for name, text in files.items():
            path = Path(name)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(text.encode())
        self.git("add", "--all")
        self.git("commit", "--quiet", "--allow-empty", "--message", "change")

    def compare(self, base, head, *arguments):
        self.commit(base)
        self.commit(head)
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            status = python_syntax.main(["HEAD~", "HEAD", *arguments])
        return status, output.getvalue()

    def test_formatting_is_the_same(self):
        status, output = self.compare({"a.py": SOURCE}, {"a.py": FORMATTED})
        self.assertEqual(
            (status, output), (0, "SAME: 1 changed Python files, 1 with the same code\n")
        )

    def test_docstring_layout_can_be_compared(self):
        self.assertEqual(
            self.compare({"a.py": SOURCE}, {"a.py": FORMATTED}, "--docstring-layout")[0], 1
        )

    def test_code_and_docstring_words_are_different(self):
        for old, new in (("a+b", "a-b"), ("value=1", "value=2"), ("Two", "Three")):
            with self.subTest(new=new):
                status, output = self.compare(
                    {"a.py": SOURCE}, {"a.py": SOURCE.replace(old, new, 1)}
                )
                self.assertEqual(status, 1)
                self.assertIn("a.py: different code", output)

    def test_moves_match_their_old_version(self):
        self.assertEqual(self.compare({"a.py": SOURCE}, {"b/c.py": SOURCE})[0], 0)
        status, output = self.compare({"a.py": SOURCE}, {"b/c.py": SOURCE.replace("a+b", "a-b")})
        self.assertEqual(status, 1)
        self.assertIn("b/c.py: different code (was a.py)", output)

    def test_a_move_git_does_not_recognize_can_be_named(self):
        base, head = {"a.py": "x = 1\n"}, {"b.py": "x   =   ( 1 ) # moved and reformatted\n"}
        self.assertEqual(self.compare(base, head)[0], 1)
        self.assertEqual(self.compare(base, head, "--move", "a.py=b.py")[0], 0)
        self.assertEqual(self.compare(base, head, "--move", "a.py=missing.py")[0], 2)

    def test_added_and_removed_files_fail_unless_allowed(self):
        for base, head, kind in (
            ({"a.py": "x = 1\n"}, {}, "removed"),
            ({}, {"a.py": "x = 1\n"}, "added"),
        ):
            with self.subTest(kind=kind):
                self.assertEqual(self.compare(base, head)[0], 1)
                self.assertEqual(self.compare(base, head, "--allow", kind)[0], 0)

    def test_unreadable_input_has_no_verdict(self):
        self.assertEqual(self.compare({"a.py": "x = 1\n"}, {"a.py": "x = (\n"})[0], 2)
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(python_syntax.main(["missing-commit"]), 2)

    def test_files_outside_the_current_directory_are_compared(self):
        self.commit({"a.py": "x = 1\n", "b/c.txt": ""})
        self.commit({"a.py": "x = 2\n", "b/c.txt": ""})
        os.chdir("b")
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(python_syntax.main(["HEAD~"]), 1)


if __name__ == "__main__":
    unittest.main()
