"""Copy upstream license files and preserve per-file attribution in both kits."""

import re
import shutil

# Include the additional license versions supplied in the original releases.
EXTRA = {
    "gcc-16.2.0": (
        "gcc/COPYING",
        "gcc/COPYING3",
        "gcc/COPYING.LIB",
        "gcc/COPYING3.LIB",
        "libcody/LICENSE",
        "libiberty/COPYING.LIB",
        "libstdc++-v3/include/pstl/LICENSE.txt",
        "include/COPYING",
        "include/COPYING3",
    ),
    "binutils-2.45": (
        "bfd/COPYING",
        "gas/COPYING",
        "include/COPYING",
        "include/COPYING3",
        "libiberty/COPYING.LIB",
    ),
    "newlib-4.4.0.20231231": ("include/COPYING", "newlib/libc/posix/COPYRIGHT"),
}
HEADERS = {
    "gcc-16.2.0": ("gcc/gcc.cc", "libgcc/libgcc2.c", "libstdc++-v3/include/std/vector"),
    "binutils-2.45": ("binutils/version.c",),
    "gmp-6.3.0": ("gmp-h.in",),
    "mpfr-4.2.2": ("src/mpfr.h",),
    "mpc-1.4.1": ("src/mpc.h",),
}
# Scope the supplementary scan to tool and library code, excluding tests and docs.
TREES = {
    "gcc-16.2.0": (
        "gcc",
        "libgcc",
        "libstdc++-v3",
        "libiberty",
        "libcpp",
        "libbacktrace",
        "libcody",
        "libdecnumber",
        "include",
        "lto-plugin",
    ),
    "binutils-2.45": (
        "bfd",
        "libctf",
        "libiberty",
        "include",
        "gas",
        "ld",
        "opcodes",
        "libsframe",
        "binutils",
    ),
    "newlib-4.4.0.20231231": ("newlib/libc", "newlib/libm", "libgloss"),
    "isl-0.28": (".",),
}
HEADER = re.compile(rb"/\*.*?\*/|(?:^\s*//[^\n]*\n)+", re.S | re.M)
TERMS = re.compile(
    rb"redistribution and use|permission (?:is )?(?:hereby )?granted|permission to "
    rb"(?:use|copy)|mit license|unicode, inc|apache (?:v|license)|spdx-license-identifier: "
    rb"(?:bsd|mit)|provided .{0,10}as is",
    re.I,
)


def file_notices(project):
    grouped = {}
    for name in HEADERS.get(project.name, ()):
        header = next(
            m.group()
            for m in HEADER.finditer((project / name).read_bytes())
            if b"Copyright" in m.group()
        )
        grouped[header] = [name]
    for folder in TREES.get(project.name, ()):
        for src in sorted((project / folder).rglob("*")):
            if src.suffix.lower() not in {
                ".c",
                ".cc",
                ".h",
                ".s",
                ".cpp",
                ".hpp",
                ".inc",
                ".tcc",
                "",
            }:
                continue
            if {"test", "tests", "testsuite", "doc", ".libs", "examples"} & set(src.parts):
                continue
            if src.is_symlink() or not src.is_file():
                continue
            with src.open("rb") as stream:
                beginning = stream.read(16384)
            comments = [m.group().strip() for m in HEADER.finditer(beginning)]
            relevant = [
                c
                for c in comments
                if TERMS.search(c)
                or (project.name.startswith("isl-") and b"copyright" in c.lower())
            ]
            if relevant:
                blocks = [c for c in comments if c in relevant or b"copyright" in c.lower()]
                grouped.setdefault(b"\n".join(blocks), []).append(str(src.relative_to(project)))
    if project.name in TREES and not grouped:
        raise ValueError(f"No attribution blocks found for {project.name}")
    return b"".join(
        ("\n".join(names) + "\n").encode() + block + b"\n\n" for block, names in grouped.items()
    )


def collect(work, dest, archives):
    for archive in archives:
        name = archive.name.split(".tar.")[0]
        project = work / name
        files = [f.name for f in project.glob("COPYING*") if f.is_file()]
        files.extend(f for f in ("LICENSE", "AUTHORS") if (project / f).is_file())
        if not any(f.startswith(("COPYING", "LICENSE")) for f in files):
            raise ValueError(f"Missing upstream license for {name}")
        for filename in files + list(EXTRA.get(name, ())):
            target = dest / name / filename
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(project / filename, target)
        notices = file_notices(project)
        if notices:
            (dest / name / "Additional-notices.txt").write_bytes(notices)
    for required in (
        "gcc-16.2.0/COPYING.RUNTIME",
        "gcc-16.2.0/COPYING3",
        "newlib-4.4.0.20231231/COPYING.NEWLIB",
        "newlib-4.4.0.20231231/COPYING.LIBGLOSS",
    ):
        if not (dest / required).is_file():
            raise ValueError(f"Missing {required}")
