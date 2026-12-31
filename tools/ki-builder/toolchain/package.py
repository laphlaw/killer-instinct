"""Package the clean Apple Silicon VR4300 toolchain and corresponding source together."""

import argparse
from datetime import date
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile

if __package__:
    from .fetch import sha256
    from .notices import collect
else:
    from fetch import sha256
    from notices import collect

HERE = Path(__file__).resolve().parent
NAME = "n64-gcc-16.2.0-macos-arm64-r1"
TARGET = "mips64-elf"
MATH = ("libgmp.10.dylib", "libisl.23.dylib", "libmpfr.6.dylib", "libmpc.3.dylib")
TOOLS = (
    "addr2line ar as c++ c++filt cpp elfedit g++ gcc gcc-ar gcc-nm gcc-ranlib gcov gcov-dump "
    "gcov-tool ld ld.bfd lto-dump nm objcopy objdump ranlib readelf size strings strip"
).split()
RECIPE = (
    "build.sh",
    "fetch.py",
    "notices.py",
    "package.py",
    "smoke.sh",
    "sources.txt",
    "LICENSE",
    "README.md",
    "NOTICES.md",
)


def output(*args):
    return subprocess.check_output(args, text=True).strip()


def inputs(folder):
    archives = []
    for line in (HERE / "sources.txt").read_text().splitlines():
        expected, url, *_ = line.split()
        path = folder / url.split("/")[-1]
        if sha256(path) != expected:
            raise ValueError(f"Source checksum mismatch for {path.name}")
        archives.append(path)
    return archives


def files(root):
    return sorted(p for p in root.rglob("*") if p.is_file())


def copy(src, dest, executable=False):
    dest.parent.mkdir(exist_ok=True, parents=True)
    shutil.copyfile(src, dest)
    dest.chmod(0o755 if executable else 0o644)


def links(path):
    lines = output("otool", "-L", path).splitlines()[1:]
    return [line.strip().split(" (compatibility")[0] for line in lines]


def normalize_prefix(path, work):
    # GCC and ld contain fallback search paths as well as the relocatable
    # search logic. Keep them out of a user-writable temporary directory.
    # Same length preserves Mach-O, archive and DWARF offsets.
    original = os.fsencode(work)
    generic = b"/opt/n64-gcc/16.2.0-darwin-r1"
    if len(original) != len(generic) or work.parent != Path("/private/tmp"):
        raise ValueError("Use the build directory created by build.sh")
    data = path.read_bytes()
    if original in data:
        path.write_bytes(data.replace(original, generic))


def relocate(src, dest, root, math):
    copy(src, dest, True)
    if output("lipo", "-archs", dest) != "arm64":
        raise ValueError(f"Not native arm64: {dest}")
    changes = []
    for ref in links(dest):
        if ref.startswith(("/usr/lib/", "/System/Library/")):
            continue
        name = Path(ref).name
        if name == dest.name and dest.suffix in (".dylib", ".so"):
            changes.extend(["-id", "@rpath/" + name])
        elif name in MATH and Path(ref) == math / name:
            local = os.path.relpath(root / "lib" / name, dest.parent)
            changes.extend(["-change", ref, "@loader_path/" + local])
        else:
            raise ValueError(f"Unexpected linked library {ref} in {src}")
    if changes:
        output("install_name_tool", *changes, dest)
    normalize_prefix(dest, math.parents[1])
    output("codesign", "--force", "--sign", "-", dest)
    output("codesign", "--verify", "--strict", dest)
    for ref in links(dest):
        if ref.startswith(("/usr/lib/", "/System/Library/")) or ref == "@rpath/" + dest.name:
            continue
        path = (dest.parent / ref.removeprefix("@loader_path/")).resolve()
        if not ref.startswith("@loader_path/") or path not in [root / "lib" / n for n in MATH]:
            raise ValueError(f"Unresolved {ref} in {dest}")


def binaries(work, root):
    prefix = work / "prefix"
    math = work / "math/lib"
    if any(prefix.rglob("libdragon*")):
        raise ValueError("Use a clean compiler prefix without an installed SDK")
    for name in MATH:
        relocate(math / name, root / "lib" / name, root, math)
    for tool in TOOLS:
        rel = Path("bin") / f"{TARGET}-{tool}"
        relocate(prefix / rel, root / rel, root, math)
    for tool in ("as", "ld"):
        rel = Path(TARGET) / "bin" / tool
        relocate(prefix / rel, root / rel, root, math)
    for name in (
        "cc1",
        "cc1plus",
        "collect2",
        "liblto_plugin.so",
        "lto-wrapper",
        "lto1",
        "g++-mapper-server",
    ):
        rel = Path("libexec/gcc") / TARGET / "16.2.0" / name
        relocate(prefix / rel, root / rel, root, math)
    for folder in ("lib/gcc/mips64-elf/16.2.0", "mips64-elf/include", "mips64-elf/lib"):
        for path in files(prefix / folder):
            rel = path.relative_to(prefix)
            if "plugin" in rel.parts or "install-tools" in rel.parts:
                continue
            if path.suffix in (".la", ".py") or any(p.endswith(".gch") for p in rel.parts):
                continue
            if not path.resolve().is_relative_to(prefix) or path.suffix in (".dylib", ".so"):
                raise ValueError(f"Unexpected target file {rel}")
            copy(path, root / rel)
            normalize_prefix(root / rel, work)
    for path in files(root):
        data = path.read_bytes()
        if any(
            text in data
            for text in (b"/Users/", b"/opt/homebrew/", b"/.codex/", b"/private/tmp/n64-gcc.")
        ):
            raise ValueError(f"Local path in {path.relative_to(root)}")


def manifest(root):
    (root / "SHA256SUMS").write_text(
        "".join(f"{sha256(path)}  {path.relative_to(root)}\n" for path in files(root))
    )


def archive(root, path):
    def metadata(info):
        info.uid = info.gid = info.mtime = 0
        info.uname = info.gname = ""
        info.mode = 0o755 if info.isdir() or info.mode & 0o111 else 0o644
        return info

    with tarfile.open(path, "w:gz" if path.suffix == ".gz" else "w") as tar:
        tar.add(root, arcname=root.name, filter=metadata)


def package(work, distfiles, dest):
    archives = inputs(distfiles)
    if dest.exists():
        raise ValueError("Choose a new output directory")
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        staging = Path(tmp)
        binary = staging / NAME
        source = staging / (NAME + "-source")
        ready = staging / "ready"
        ready.mkdir()
        print("Checking compiler and relocating native dependencies", flush=True)
        binaries(work, binary)
        print("Building source and license inventory", flush=True)
        for name in RECIPE:
            copy(HERE / name, source / name, name.endswith(".sh"))
        for name in ("LICENSE", "NOTICES.md", "sources.txt", "smoke.sh"):
            copy(source / name, binary / name, name.endswith(".sh"))
        copy(HERE / "USAGE.md", source / "USAGE.md")
        copy(HERE / "USAGE.md", binary / "README.md")
        for path in archives:
            copy(path, source / "distfiles" / path.name)
        collect(work, source / "licenses", archives)
        shutil.copytree(source / "licenses", binary / "licenses")
        versions = [
            f"Packaged {date.today().isoformat()}",
            "Packaging changes include normalized prefixes, local library references and ad-hoc signatures.",
            output("sw_vers"),
            output("uname", "-m"),
            output("clang", "--version").splitlines()[0],
            "SDK " + output("xcrun", "--show-sdk-version"),
            output("/opt/homebrew/opt/make/libexec/gnubin/make", "--version").splitlines()[0],
            output("/opt/homebrew/opt/gnu-sed/libexec/gnubin/sed", "--version")
            .splitlines()[0]
            .split("/")[-1],
            output("/opt/homebrew/opt/texinfo/bin/makeinfo", "--version").splitlines()[0],
        ]
        for root in (source, binary):
            (root / "BUILD.txt").write_text("\n".join(versions) + "\n")
            manifest(root)
        subprocess.run(
            ["/bin/bash", binary / "smoke.sh", binary],
            check=True,
            env={"PATH": "/usr/bin:/bin", "HOME": "/var/empty"},
        )
        archive(binary, ready / (binary.name + ".tar.gz"))
        archive(source, ready / (source.name + ".tar"))
        manifest(ready)
        ready.rename(dest)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("work", type=Path)
    parser.add_argument("distfiles", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    package(args.work.resolve(), args.distfiles.resolve(), args.output.resolve())
