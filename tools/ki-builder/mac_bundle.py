"""Assemble a private Apple Silicon builder from a pinned developer installation."""

import argparse
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

import native_helpers as helpers

ROOT = helpers.ROOT
SDK_TOOLS = (
    "mkasset mkdfs n64dso n64dso-extern n64dso-msym n64elfcompress n64sym n64tool ed64romconfig"
)
GCC_TOOLS = "gcc g++ as ld objcopy objdump nm size strip readelf addr2line ar gcc-ar ranlib"
SYSTEM_TOOLS = "awk cat cmp cp grep mkdir mktemp mv rm sed touch tr uname"
SHASUM = """#!/bin/sh
set -eu
[ "$1" = -a ] && [ "$2" = 256 ] && [ "$#" = 3 ] || exit 2
exec python3 -c 'import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],"rb").read()).hexdigest())' "$3"
"""


def launcher(bootstrap):
    sdk_env = 'N64_SDK_ROOT="$base/n64"'
    if bootstrap:
        sdk_env = 'KI_SDK_CACHE="$HOME/Library/Caches/ki-build"'
    return f"""#!/bin/sh
set -eu
base=$(CDPATH= cd -P -- "${{0%/*}}" && pwd)
exec /usr/bin/env -i HOME=/var/empty TMPDIR=/tmp LC_ALL=C \\
    PATH="$base/bin" KI_MAC_BUNDLE="$base" {sdk_env} \\
    PYTHONHOME="$base" PYTHONNOUSERSITE=1 PYTHONDONTWRITEBYTECODE=1 \\
    "$base/bin/python3" -Bs "$base/source/tools/ki-builder/native_build.py" "$@"
"""


def copy(src, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dest)
    dest.chmod(0o755 if os.access(src, os.X_OK) else 0o644)
    return dest


def script(path, text):
    path.write_text(text)
    path.chmod(0o755)


def command(*args, **kwargs):
    return subprocess.check_output(args, text=True, **kwargs)


def links(path):
    lines = command("otool", "-arch", "arm64", "-L", path).splitlines()
    return [line.strip().split(" (compatibility")[0] for line in lines if line.startswith("\t")]


class Libraries:
    """Copy non-system Mach-O dependencies and make their install names relative."""

    def __init__(self, base):
        self.base = base
        self.origins = {}

    def library(self, src):
        # Python and Homebrew can carry different versions of the same library.
        group = "python-deps" if src.is_relative_to(sys.base_prefix) else ""
        dest = self.base / "lib" / group / src.name
        if dest in self.origins:
            if self.origins[dest] != src.resolve():
                raise ValueError(f"Library name collision for {src}")
        else:
            self.origins[dest] = src.resolve()
            self.relocate(copy(src, dest), dylib=True)
        return dest

    def relocate(self, path, dylib=False):
        changes = []
        dependencies = links(path)
        if dylib:
            changes.extend(["-id", f"@rpath/{path.name}"])
            dependencies = dependencies[1:]
        for ref in dependencies:
            if ref.startswith(("/usr/lib/", "/System/Library/")):
                continue
            if ref == "@rpath/libclang_rt.asan_osx_dynamic.dylib":
                directory = Path(command("clang", "--print-resource-dir").strip()) / "lib/darwin"
                src = directory / Path(ref).name
                changes.extend(["-delete_rpath", str(directory)])
            elif ref.startswith("/"):
                src = Path(ref)
            else:
                raise ValueError(f"Unknown library reference {ref} in {path}")
            local = self.library(src)
            changes.extend(["-change", ref, "@loader_path/" + os.path.relpath(local, path.parent)])
        if changes:
            command("install_name_tool", *changes, path)
            command("codesign", "--force", "--sign", "-", path)


def python_runtime(base, libs):
    prefix = Path(sys.base_prefix)
    version = f"python{sys.version_info.major}.{sys.version_info.minor}"
    executable = prefix / "Resources/Python.app/Contents/MacOS/Python"
    libs.relocate(copy(executable, base / "bin/python3"))
    stdlib = base / "lib" / version
    shutil.copytree(
        prefix / "lib" / version,
        stdlib,
        ignore=shutil.ignore_patterns(
            "site-packages",
            "__pycache__",
            "test",
            "tests",
            "idlelib",
            "tkinter",
            "_tkinter*",
            "ensurepip",
            "venv",
            "config-*",
        ),
    )
    for module in (stdlib / "lib-dynload").glob("*.so"):
        libs.relocate(module)
    requirements = base / "source/tools/assets/requirements.txt"
    command(
        sys.executable,
        "-m",
        "pip",
        "--isolated",
        "install",
        "--no-index",
        "--no-compile",
        "--only-binary=:all:",
        "--find-links",
        ROOT / "build/native-wheels",
        "--target",
        stdlib / "site-packages",
        "-r",
        requirements,
    )
    (base / "requirements.sha256").write_text(helpers.digest(requirements) + "\n")


def sdk_tools(base, libs, bootstrap=False):
    root = helpers.sdk_common().parents[3]
    target = base / "n64"
    for name in SDK_TOOLS.split():
        relative = Path("sdk/bin") / name
        libs.relocate(copy(root / relative, target / relative))
    for name in GCC_TOOLS.split():
        relative = Path("toolchain/bin") / f"mips64-elf-{name}"
        libs.relocate(copy(root / relative, target / relative))
    for name in ("as", "ld"):
        relative = Path("toolchain/mips64-elf/bin") / name
        libs.relocate(copy(root / relative, target / relative))
    for name in ("cc1", "cc1plus", "collect2", "liblto_plugin.so", "lto-wrapper"):
        relative = Path("toolchain/libexec/gcc/mips64-elf/14.2.0") / name
        libs.relocate(copy(root / relative, target / relative))

    # Older developer installations also installed libdragon into GCC's sysroot.
    # Exclude the SDK install tree and the retired DFS header from that copy.
    def ignore(directory, names):
        omitted = {"el", "soft-float", "install-tools", "plugin", ".git", "__pycache__"}
        path = Path(directory)
        if bootstrap and path.is_relative_to(root / "toolchain/mips64-elf"):
            mirror = root / "sdk" / path.relative_to(root / "toolchain")
            omitted.update(name for name in names if (mirror / name).is_file())
            omitted.add("dfsinternal.h")
        return omitted

    for relative in (
        "toolchain/lib/gcc/mips64-elf",
        "toolchain/mips64-elf/include",
        "toolchain/mips64-elf/lib",
    ):
        shutil.copytree(root / relative, target / relative, ignore=ignore)
    if bootstrap:
        return
    for relative in (
        "sdk/include",
        "sdk/mips64-elf",
        "src/libdragon/src",
        "src/libdragon/include",
        "src/libdragon/tools/common",
        "src/tiny3d/src",
    ):
        shutil.copytree(root / relative, target / relative, ignore=ignore)
    copy(root / "src/tiny3d/Makefile", target / "src/tiny3d/Makefile")
    patches = base / "source/platform/n64/third_party"
    command(
        "patch",
        "-s",
        "-f",
        "-F",
        "0",
        "-p1",
        "-i",
        patches / "tiny3d/chicago_rooftop.patch",
        cwd=target / "src/tiny3d",
    )
    command(
        "patch",
        "-s",
        "-f",
        "-F",
        "0",
        target / "src/libdragon/src/video/pl_mpeg/pl_mpeg.h",
        "-i",
        patches / "libdragon/mpeg1-chroma.patch",
    )


def audit(base):
    """Reject external links, including indirect dependencies in the Python wheels."""
    base = base.resolve()
    system = {Path(shutil.which(name, path="/bin:/usr/bin")) for name in SYSTEM_TOOLS.split()}
    count = 0
    for path in base.rglob("*"):
        if path.is_symlink():
            dest = path.resolve(strict=True)
            if not dest.is_relative_to(base) and dest not in system:
                raise ValueError(f"Unexpected external symlink {path}")
            continue
        if not path.is_file():
            continue
        with path.open("rb") as stream:
            # 64-bit little-endian Mach-O, FAT and FAT64.
            if stream.read(4).hex() not in ("cffaedfe", "cafebabe", "cafebabf"):
                continue
        count += 1
        refs = links(path)
        # otool lists a dynamic library's own install name first.
        if path.suffix == ".dylib" or path.name == "Python":
            refs = refs[1:]
        for ref in refs:
            if ref.startswith(("/usr/lib/", "/System/Library/")):
                continue
            if ref.startswith("@loader_path/"):
                target = (path.parent / ref.removeprefix("@loader_path/")).resolve(strict=True)
                if target.is_relative_to(base):
                    continue
            raise ValueError(f"External dependency {ref} in {path}")
    return count


def assemble(base, bootstrap=False):
    revision = helpers.revision()
    original = ROOT / "build/native-helpers"
    helpers.verify(original, revision)
    source = base / "source"
    source.mkdir()
    helpers.export_source(source, revision)
    (base / "revision").write_text(revision + "\n")
    libs = Libraries(base)
    print("Preparing tools and libraries", flush=True)
    for name in ("chdman", "ffmpeg", "gmake"):
        executable = shutil.which(name)
        if not executable:
            raise SystemExit(f"Missing developer tool {name}")
        libs.relocate(copy(Path(executable), base / "bin" / name))
    for name in ("lz4", "zstd"):
        prefix = Path(command("brew", "--prefix", name).strip())
        libs.library(prefix / "lib" / f"lib{name}.dylib")
    for name in SYSTEM_TOOLS.split():
        path = shutil.which(name, path="/bin:/usr/bin")
        (base / "bin" / name).symlink_to(path)
    script(base / "bin/shasum", SHASUM)
    script(base / "ki-build", launcher(bootstrap))
    print("Preparing Python", flush=True)
    python_runtime(base, libs)
    print("Preparing N64 SDK", flush=True)
    sdk_tools(base, libs, bootstrap)
    folder = base / "helpers"
    for name in (*helpers.PROGRAMS, helpers.LIBRARY):
        copy(original / name, folder / name)
    libs.relocate(folder / "export-fall")
    manifest = json.loads((original / "manifest.json").read_text())
    manifest["files"]["export-fall"] = helpers.digest(folder / "export-fall")
    (folder / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Checked {audit(base)} native files", flush=True)
    help_text = command(base / "ki-build", "--help")
    if bootstrap and "--setup" not in help_text:
        raise ValueError("The selected Git commit does not contain first-run SDK support.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--bootstrap",
        action="store_true",
        help="Download SDK sources and build libdragon on first use",
    )
    parser.add_argument("--output", type=Path, default=ROOT / "build/KI-Mac")
    args = parser.parse_args()
    if sys.platform != "darwin" or platform.machine() != "arm64":
        parser.error("This prototype requires Apple Silicon.")
    output = args.output.resolve()
    if output.exists() or any(c.isspace() for c in str(output)):
        parser.error("Choose a new output path without spaces.")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as staging:
        base = Path(staging) / "bundle"
        base.mkdir()
        assemble(base, args.bootstrap)
        base.rename(output)
    print(f"Ready: {output / 'ki-build'}")


if __name__ == "__main__":
    main()
