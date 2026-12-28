#!/usr/bin/env python3
"""Check whether a refactor changed the compiled game by comparing two commits.

Exit status: 0 the same, 1 different, 2 no verdict.
See docs/testing.md for what is compared and what is ignored.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile

import builds
import compare

CACHED_SOURCES = ("builds.py", "neutral_cc.py", "components.mk")


def default_base(head):
    for main in ("origin/main", "main"):
        try:
            return builds.git("merge-base", head, main)
        except builds.BuildFailed:
            continue
    raise builds.BuildFailed("Cannot find main. Pass --base.")


def tool_versions(settings):
    """Text that changes when a compiler or SDK does."""
    library = builds.n64_library(settings)
    texts = [builds.sha256(library) if library.is_file() else ""]
    for command in (
        [builds.n64_tool(settings, "gcc"), "--version"],
        ["xcrun", "clang", "--version"],
        ["xcrun", "--show-sdk-version"],
    ):
        try:
            texts.append(subprocess.run(command, capture_output=True, text=True).stdout)
        except OSError:
            texts.append("")
    return texts


def fingerprint(settings, renames):
    """Identify everything but the commit that decides a result."""
    sources = [builds.sha256(builds.HERE / name) for name in CACHED_SOURCES]
    identity = [renames, sorted(settings.items()), sources, tool_versions(settings)]
    return hashlib.sha256(json.dumps(identity).encode()).hexdigest()[:16]


class Cache:
    """Hashes from earlier builds, stored by commit and fingerprint."""

    def __init__(self, directory, identity):
        self.directory, self.identity = directory, identity

    def path(self, commit, part):
        return self.directory / f"{commit}-{self.identity}-{part}.json"

    def load(self, commit, part):
        try:
            return json.loads(self.path(commit, part).read_text())
        except (OSError, ValueError):
            return None

    def store(self, commit, part, result):
        self.directory.mkdir(parents=True, exist_ok=True)
        descriptor, name = tempfile.mkstemp(dir=self.directory)
        with os.fdopen(descriptor, "w") as file:
            json.dump(result, file)
        os.replace(name, self.path(commit, part))


def default_cache():
    home = os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache"
    return Path(home) / "ki-port/verify-identical"


def collect(label, commit, parts, cache, reuse, make_builder):
    """Return the results for a commit, building what the cache does not hold."""
    results, builder = {}, None
    for part in parts:
        result = cache.load(commit, part) if reuse else None
        if result is None:
            builder = builder or make_builder(label, commit)
            result, seconds = builder.build(part)
            cache.store(commit, part, result)
            print(f"{label} {commit[:12]} {part}: built in {seconds:.0f} s")
        else:
            print(f"{label} {commit[:12]} {part}: cached")
        results[part] = result
    return results


def parse(arguments):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--base", help="commit to compare with (default: where HEAD left main)")
    parser.add_argument("--head", default="HEAD", help="commit under review (default: HEAD)")
    parser.add_argument(
        "--parts",
        nargs="+",
        choices=builds.PARTS,
        default=list(builds.PARTS),
        help="what to build (default: everything)",
    )
    parser.add_argument(
        "--renames", action="store_true", help="ignore assertion text and macOS symbol names"
    )
    parser.add_argument("--jobs", "-j", type=int, default=4, help="parallel compiles (default: 4)")
    parser.add_argument("--rebuild", action="store_true", help="do not reuse the cached base")
    parser.add_argument(
        "--keep",
        type=Path,
        metavar="DIR",
        help="build both sides in this new directory and keep it",
    )
    parser.add_argument("--cache", type=Path, default=default_cache(), help="cache directory")
    return parser.parse_args(arguments)


def run(options, work):
    head = builds.git("rev-parse", "--verify", f"{options.head}^{{commit}}")
    base = (
        builds.git("rev-parse", "--verify", f"{options.base}^{{commit}}")
        if options.base
        else default_base(head)
    )
    if options.head == "HEAD" and builds.git("status", "--porcelain", "--untracked-files=no"):
        print("Warning: uncommitted changes are not compared")
    if base == head:
        print("Note: base and head are the same commit; this only tests that builds repeat")
    cache = Cache(options.cache, fingerprint(builds.build_settings(), options.renames))
    parts = [part for part in builds.PARTS if part in options.parts]

    def make_builder(label, commit):
        return builds.Builder(
            commit, work / label, options.jobs, options.renames, bool(options.keep)
        )

    # Only the base may come from the cache, so a verdict always involves a build.
    reuse = not options.rebuild and not options.keep
    before = collect("base", base, parts, cache, reuse, make_builder)
    after = collect("head", head, parts, cache, False, make_builder)
    verdict, lines = compare.compare(before, after)
    print("\n".join(["", *lines, ""]))
    if verdict == compare.DIFFERENT and reuse:
        print("If an input or tool changed since the base was cached, try again with --rebuild.")
    print(
        f"{verdict}: {base[:12]} and {head[:12]}"
        + (" (ignoring renames)" if options.renames else "")
    )
    return int(verdict == compare.DIFFERENT)


def stop(signum, frame):
    raise SystemExit(128 + signum)


def main(arguments=None):
    options = parse(arguments)
    signal.signal(signal.SIGTERM, stop)  # so that temporary files are removed
    try:
        if options.keep:
            options.keep.mkdir(parents=True)
            return run(options, options.keep.resolve())
        with tempfile.TemporaryDirectory(prefix="ki-verify-") as work:
            return run(options, Path(work).resolve())
    except (builds.BuildFailed, compare.CannotCompare, OSError, ValueError) as error:
        print(f"NO VERDICT: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.stdout.reconfigure(line_buffering=True)  # progress shows up in logs
    raise SystemExit(main())
