#!/usr/bin/env python3
"""Report whether Python files have the same syntax tree in two commits.

Use it for formatting, where every file must match, and for moves, where a
renamed file must match its old version. A matching tree means the same code,
not the same behavior: a moved script may still look for files in the wrong
place. Comments, layout and docstring indentation are ignored.

Exit status: 0 the same, 1 different, 2 a file or commit could not be read.
"""

import argparse
import ast
import inspect
import subprocess
import sys


class CannotRead(Exception):
    """A commit or file could not be read."""


def git(*arguments):
    result = subprocess.run(["git", *arguments], capture_output=True)
    if result.returncode:
        raise CannotRead(result.stderr.decode(errors="replace").strip())
    return result.stdout


def clean_docstrings(tree):
    """Drop the docstring indentation a formatter may change."""
    for node in ast.walk(tree):
        if not isinstance(node, (ast.Module, ast.ClassDef, ast.FunctionDef, ast.AsyncFunctionDef)):
            continue
        if ast.get_docstring(node, clean=False) is not None:
            value = node.body[0].value
            value.value = inspect.cleandoc(value.value)


def syntax(source, name, docstring_layout):
    try:
        tree = ast.parse(source, name)
    except (SyntaxError, ValueError) as error:
        raise CannotRead(f"{name}: {error}") from error
    if not docstring_layout:
        clean_docstrings(tree)
    return ast.dump(tree)


def changed_files(base, head):
    """Return (old path, new path) of every changed Python file. One of them is
    None for an added or removed file."""
    fields = (
        git("diff", "--name-status", "-z", "--find-renames", base, head, "--", ":(top,glob)**/*.py")
        .decode()
        .split("\0")[:-1]
    )
    pairs, index = [], 0
    while index < len(fields):
        kind = fields[index][0]
        if kind == "R":
            pairs.append((fields[index + 1], fields[index + 2]))
            index += 3
            continue
        path = fields[index + 1]
        pairs.append((None if kind == "A" else path, None if kind == "D" else path))
        index += 2
    return pairs


def apply_moves(pairs, moves):
    """Pair up files that Git did not recognize as renamed."""
    unknown = sorted(
        {path for move in moves for path in move} - {path for pair in pairs for path in pair}
    )
    if unknown:
        raise CannotRead(f"--move names an unchanged file: {', '.join(unknown)}")
    named = {path for move in moves for path in move}
    return [pair for pair in pairs if not named & set(pair)] + list(moves)


def compare(pairs, read_base, read_head, docstring_layout=False):
    """Return {path: problem} for the pairs that are not the same code."""
    problems = {}
    for old, new in pairs:
        if old is None:
            problems[new] = "added"
        elif new is None:
            problems[old] = "removed"
        elif syntax(read_base(old), old, docstring_layout) != syntax(
            read_head(new), new, docstring_layout
        ):
            problems[new] = "different code" + (f" (was {old})" if old != new else "")
    return problems


def parse(arguments):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("base", help="commit before the change")
    parser.add_argument("head", nargs="?", default="HEAD", help="commit after it (default: HEAD)")
    parser.add_argument(
        "--move",
        action="append",
        default=[],
        metavar="OLD=NEW",
        help="compare two paths that Git does not see as a rename",
    )
    parser.add_argument(
        "--docstring-layout", action="store_true", help="also compare docstring indentation"
    )
    parser.add_argument(
        "--allow",
        nargs="+",
        choices=("added", "removed"),
        default=[],
        help="do not fail for these files",
    )
    return parser.parse_args(arguments)


def main(arguments=None):
    options = parse(arguments)
    try:
        moves = [tuple(move.split("=", 1)) for move in options.move]
        if any(len(move) != 2 for move in moves):
            raise CannotRead("--move needs OLD=NEW")
        pairs = apply_moves(changed_files(options.base, options.head), moves)
        problems = compare(
            pairs,
            lambda path: git("show", f"{options.base}:{path}"),
            lambda path: git("show", f"{options.head}:{path}"),
            options.docstring_layout,
        )
    except CannotRead as error:
        print(f"NO VERDICT: {error}", file=sys.stderr)
        return 2
    for path, problem in sorted(problems.items()):
        print(f"{path}: {problem}")
    failed = [problem for problem in problems.values() if problem not in options.allow]
    print(
        f"{'DIFFERENT' if failed else 'SAME'}: {len(pairs)} changed Python files, "
        f"{len(pairs) - len(problems)} with the same code"
    )
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
