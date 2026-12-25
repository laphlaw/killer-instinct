#!/usr/bin/env python3
"""Run a C compiler so that moving or renaming code does not change its output.

    neutral_cc.py [--renames] COMPILER ARGUMENTS...

Every C, C++ and Objective-C compile gets a fixed __LINE__, __FILE__ and
__FILE_NAME__. Clang keeps the real __LINE__ in C++, because libc++ builds unique
names from it, and writes no debug information. GCC keeps debug information,
because turning it off changes the N64 code. Other commands run unchanged.

--renames also replaces the text an assertion prints: the expression and the
function name passed to a function in ASSERTION_TEXT. The assertion's condition
and any formatted message are still compiled as written.
"""

import os
from pathlib import Path
import re
import subprocess
import sys

# Preprocessed output has a different language name for each source suffix.
LANGUAGES = {
    ".c": "cpp-output",
    ".cpp": "c++-cpp-output",
    ".m": "objective-c-cpp-output",
}
NEUTRAL = ["-Wno-error", "-Wno-builtin-macro-redefined", '-D__FILE__="f"', '-D__FILE_NAME__="f"']
NEUTRAL_LINE = "-D__LINE__=1"

# Argument positions of the function name and expression text.
ASSERTION_TEXT = {
    "__assert_func": (2, 3),  # newlib: file, line, function, expression
    "debug_assert_func_f": (2, 3),  # libdragon: the same, then a message
    "__assert_rtn": (0, 3),  # macOS: function, file, line, expression
}
FUNCTION_NAMES = {"__func__", "__FUNCTION__", "__PRETTY_FUNCTION__"}
TOKEN = re.compile(
    r"""R"([^ ()\\\n]*)\(.*?\)\1"         # raw string
      | "(?:\\.|[^"\\\n])*"               # string
      | '(?:\\.|[^'\\\n])*'               # character
      | [A-Za-z_]\w*                      # identifier
      | \.?\d(?:[\w.]|'\w)*               # number
      | \s+ | .""",
    re.S | re.X,
)


def call_arguments(tokens, start):
    """Return the token index range of each argument of the call whose
    parenthesis is at `start`, or an empty list if it never closes."""
    arguments, depth, first = [], 0, start + 1
    for index in range(start, len(tokens)):
        token = tokens[index]
        if token in ("(", "[", "{"):
            depth += 1
        elif token in (")", "]", "}"):
            depth -= 1
            if not depth:
                return [*arguments, range(first, index)]
        elif token == "," and depth == 1:
            arguments.append(range(first, index))
            first = index + 1
    return []


def is_text(tokens):
    """Whether an argument is only string literals or the function's name.
    A declaration's parameter types are not, so they stay as written."""
    tokens = [token for token in tokens if not token.isspace()]
    return bool(tokens) and (
        all(token.startswith('"') for token in tokens)
        or (len(tokens) == 1 and tokens[0] in FUNCTION_NAMES)
    )


def mask_assertion_text(source):
    """Replace assertion text in preprocessed source."""
    if not any(name in source for name in ASSERTION_TEXT):
        return source
    tokens = [match.group() for match in TOKEN.finditer(source)]
    for index, token in enumerate(tokens):
        if token not in ASSERTION_TEXT:
            continue
        start = index + 1
        while start < len(tokens) and tokens[start].isspace():
            start += 1
        if start == len(tokens) or tokens[start] != "(":
            continue
        arguments = call_arguments(tokens, start)
        for position in ASSERTION_TEXT[token]:
            if position < len(arguments):
                span = arguments[position]
                if is_text(tokens[span.start : span.stop]):
                    tokens[span.start : span.stop] = ['"x"'] + [""] * (len(span) - 1)
    return "".join(tokens)


def source_language(arguments):
    """Return the suffix of the source being compiled, or None."""
    if "-c" not in arguments:
        return None
    suffixes = [Path(argument).suffix for argument in arguments if not argument.startswith("-")]
    return next((suffix for suffix in suffixes if suffix in LANGUAGES), None)


def neutral_flags(command, language):
    clang = any(Path(word).name.startswith("clang") for word in command[:2])
    line = [] if clang and language == ".cpp" else [NEUTRAL_LINE]
    return [*NEUTRAL, *line, *(["-g0"] if clang else [])]


def compile_masked(command, language, flags):
    """Preprocess, mask the assertion text, then compile the result."""
    source = next(
        index
        for index, argument in enumerate(command)
        if not argument.startswith("-") and Path(argument).suffix == language
    )
    output = command.index("-o") + 1
    masked = Path(command[output] + ".masked")
    # Dependency files are only for incremental builds.
    keep = [argument for argument in command if argument not in ("-MMD", "-MD", "-MP")]
    preprocess = [argument for argument in keep if argument != "-c"]
    preprocess[preprocess.index("-o") + 1] = "-"
    result = subprocess.run([*preprocess, *flags, "-E", "-P"], stdout=subprocess.PIPE)
    if result.returncode:
        return result.returncode
    try:
        # latin-1 keeps every byte.
        text = mask_assertion_text(result.stdout.decode("latin-1"))
        masked.write_bytes(text.encode("latin-1"))
        at = keep.index(command[source])
        keep[at : at + 1] = ["-x", LANGUAGES[language], str(masked), "-x", "none"]
        debug = ["-g0"] if "-g0" in flags else []
        return subprocess.call([*keep, *debug, "-w", "-Wno-error"])
    finally:
        masked.unlink(missing_ok=True)


def main(arguments):
    renames = arguments[:1] == ["--renames"]
    command = arguments[1:] if renames else arguments
    if not command:
        raise SystemExit("Supply a compiler command")
    language = source_language(command)
    if language is None:
        os.execvp(command[0], command)
    flags = neutral_flags(command, language)
    if renames:
        return compile_masked(command, language, flags)
    os.execvp(command[0], [*command, *flags])


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
