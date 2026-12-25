#!/usr/bin/env python3
"""Inventory conditional compilation in the N64 sources.

Counts opening and alternative directives separately from include guards and
compiler guards, and lists where each build flag is tested. --check rejects a
build flag that conditional_policy.json does not allow in that file.
"""

import argparse
from collections import Counter, defaultdict
from fnmatch import fnmatch
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[3]
SOURCES = ROOT / "platform/n64/src"
POLICY = Path(__file__).with_name("conditional_policy.json")
SUFFIXES = {".c", ".cpp", ".h", ".inc", ".S", ".patch"}
DIRECTIVE = re.compile(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif|define)\b(.*)")
WORD = re.compile(r"\b[A-Za-z_]\w*")
# Toolchain, platform and language conditions are not build variants.
COMPILER = re.compile(
    r"^(N64|__\w+|NDEBUG|LIBDRAGON_\w+|UINT\w+|INT\w+|SIZE_MAX|TICKS_PER_SECOND)$"
)


def logical_lines(text):
    """Yield (line number, text) with continuations joined and comments removed."""
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m[0].count("\n") or " ", text, flags=re.S)
    number = 1
    lines = text.split("\n")
    while lines:
        start, joined, used = number, lines.pop(0), 1
        while joined.endswith("\\") and lines:
            joined = joined[:-1] + " " + lines.pop(0)
            used += 1
        number += used
        yield start, joined


def scan(path):
    """Return the opening and alternative directives of one source file."""
    found, directives = [], []
    patch = path.suffix == ".patch"
    for number, line in logical_lines(path.read_text(errors="replace")):
        if patch:
            if not line.startswith("+") or line.startswith("+++"):
                continue
            line = line[1:]
        match = DIRECTIVE.match(line)
        if match:
            directives.append((number, match[1], match[2].split("//")[0].strip()))
    for index, (number, kind, body) in enumerate(directives):
        if kind == "define":
            continue
        if kind in ("else", "endif"):
            continue
        flags = [word for word in WORD.findall(body) if word != "defined"]
        following = directives[index + 1] if index + 1 < len(directives) else None
        if (
            kind == "ifndef"
            and following
            and following[1] == "define"
            and WORD.findall(following[2])[:1] == flags[:1]
        ):
            category = (
                "include-guard" if index == 0 and len(following[2].split()) == 1 else "default"
            )
        elif flags and all(COMPILER.match(w) for w in flags):
            category = "compiler"
        elif not flags:
            category = "constant"
        else:
            category = "variant"
        found.append(dict(line=number, kind=kind, text=body, flags=flags, category=category))
    return found


def inventory(root=SOURCES):
    files, tested, categories = {}, defaultdict(set), Counter()
    paths = [*root.rglob("*")]
    if root.name == "src":
        paths += [*root.parent.glob("*.h"), *(root.parent / "third_party/dcs").glob("*")]
    for path in sorted(paths):
        if path.suffix not in SUFFIXES or not path.is_file():
            continue
        found = scan(path)
        if not found:
            continue
        name = path.relative_to(root if path.is_relative_to(root) else root.parent).as_posix()
        files[name] = found
        for item in found:
            categories[item["category"]] += 1
            for flag in item["flags"]:
                if not COMPILER.match(flag):
                    tested[flag].add(name)
    return files, {flag: sorted(names) for flag, names in sorted(tested.items())}, categories


def check(files, policy):
    """Return the variant guards the policy does not allow, and unused policy entries."""
    errors, used = [], set()
    for name, found in files.items():
        for item in found:
            if item["category"] not in ("variant", "default"):
                continue
            for flag in item["flags"]:
                if COMPILER.match(flag):
                    continue
                allowed = [
                    rule
                    for rule in policy
                    if flag in rule["flags"]
                    and any(fnmatch(name, pattern) for pattern in rule["paths"])
                ]
                if not allowed:
                    errors.append(
                        f"{name}:{item['line']}: #{item['kind']} {item['text']}: {flag} is not allowed here"
                    )
                for rule in allowed:
                    used.add((id(rule), flag))
                    used.update((id(rule), path) for path in rule["paths"] if fnmatch(name, path))
    for rule in policy:
        errors.extend(
            f"conditional_policy.json: {entry} no longer matches a guard ({rule['reason']})"
            for entry in (*rule["flags"], *rule["paths"])
            if (id(rule), entry) not in used
        )
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", type=Path, help="write the complete inventory")
    parser.add_argument("--top", type=int, default=20)
    parser.add_argument(
        "--check", action="store_true", help="apply the policy and print only violations"
    )
    args = parser.parse_args()
    files, tested, categories = inventory()
    if args.json:
        args.json.write_text(
            json.dumps(dict(files=files, flags=tested, categories=categories), indent=1) + "\n"
        )
    if args.check:
        errors = check(files, json.loads(POLICY.read_text()))
        print("\n".join(errors) or "PASS N64 conditional compilation policy")
        raise SystemExit(bool(errors))
    total = sum(map(len, files.values()))
    print(
        f"{total} conditional directives in {len(files)} files: "
        + ", ".join(f"{count} {name}" for name, count in categories.most_common())
    )
    for name, found in sorted(files.items(), key=lambda row: -len(row[1]))[: args.top]:
        counts = Counter(item["category"] for item in found)
        print(f"{len(found):4} {name}  " + " ".join(f"{k}={v}" for k, v in counts.most_common()))


if __name__ == "__main__":
    main()
