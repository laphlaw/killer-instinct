"""Verified source downloads and SDK installation for the native builders."""

import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile

from native_helpers import digest

# Verify GitHub's compressed source archives before reading any build rules.
ARCHIVES = {
    "n64brew/libdragon": "6b90a13a345926a03286e40c6457bb1e09cf2f2c1727a06c97ca9f72671c2cf1",
    "HailToDodongo/tiny3d": "67217f89374a9acb94fc5d9723880dd9c5307e194a5db621cc1adc85821c28ba",
}
LIBDRAGON = "35de90cb1a89ee20cc2c3ced523f005fd5aef436cfe9fc3b18ccd0a687982ddf"
PATCHES = ("tiny3d/chicago_rooftop.patch", "libdragon/mpeg1-chroma.patch")


def unpack(archive, destination, revision, expected, *, host_tools=False):
    if digest(archive) != expected:
        raise ValueError(f"SHA-256 mismatch for {archive.name}")
    allowed = {"Makefile", "src"}
    if destination.name == "libdragon":
        allowed.update(("include", "n64.mk", "libdragon.version", "n64.ld", "rsp.ld", "dso.ld"))
    if host_tools and destination.name == "libdragon":
        allowed.add("tools")
    with tarfile.open(archive, "r:gz") as tar:
        for member in tar:
            path = Path(member.name)
            if len(path.parts) < 2 or not path.parts[0].endswith("-" + revision):
                continue
            relative = Path(*path.parts[1:])
            if relative.parts[0] not in allowed and relative.parts[:2] != ("tools", "common"):
                continue
            if ".." in path.parts or not (member.isdir() or member.isfile()):
                raise ValueError(f"Invalid SDK archive entry {path}")
            tar.extract(member.replace(name=str(relative)), destination, filter="data")
    if not (destination / "Makefile").is_file():
        raise ValueError(f"Wrong SDK revision in {archive.name}")


def fetch(repo, revision, work, destination, *, host_tools=False):
    archive = work / (destination.name + ".tar.gz")
    print(f"Downloading {repo} at {revision[:12]}", flush=True)
    subprocess.run(
        [
            "curl" if host_tools else "/usr/bin/curl",
            "-q",
            "--proto",
            "=https",
            "-fsSL",
            "--retry",
            "2",
            "--connect-timeout",
            "15",
            "--max-time",
            "300",
            "--output",
            archive,
            f"https://codeload.github.com/{repo}/tar.gz/{revision}",
        ],
        check=True,
    )
    unpack(archive, destination, revision, ARCHIVES[repo], host_tools=host_tools)


def normalize(dragon, lib, compiler, work, *, expected=LIBDRAGON):
    # Strip debug paths and normalize archive timestamps. Verify the exact
    # reference archive before enabling the packet ABI in profiles/game.mk.
    library = lib / "libdragon.a"
    subprocess.run(
        [compiler / "mips64-elf-objcopy", "-D", "-g", library, work / "normalized.a"], check=True
    )
    if digest(work / "normalized.a") != expected:
        raise ValueError("Compiled libdragon differs from the pinned N64 library")
    (work / "normalized.a").replace(library)
    shutil.rmtree(dragon / "build")
    for name in ("libdragon.a", "libdragonsys.a"):
        (dragon / name).unlink()


def install(bundle, root, work, pins, patches):
    for repo in ARCHIVES:
        fetch(repo, pins[repo], work, root / "src" / repo.split("/")[1])
    dragon = root / "src/libdragon"
    sdk = root / "sdk"
    lib = sdk / "mips64-elf/lib"
    lib.mkdir(parents=True)
    (sdk / "bin").symlink_to(bundle / "n64/sdk/bin")
    (root / "toolchain").symlink_to(bundle / "n64/toolchain")
    # RSP objects need the linker script before the install target runs.
    shutil.copyfile(dragon / "rsp.ld", lib / "rsp.ld")
    (work / "install").symlink_to("/usr/bin/install")
    compiler = root / "toolchain/bin"
    env = dict(
        os.environ,
        N64_INST=str(sdk),
        N64_GCCPREFIX=str(root / "toolchain"),
        PATH=f"{compiler}:{bundle}/bin:{work}",
    )
    print("Compiling libdragon with the N64 compiler", flush=True)
    result = subprocess.run(
        ["gmake", "-j4", "install"],
        cwd=dragon,
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    if result.returncode:
        raise ValueError("libdragon build failed\n" + result.stdout[-3000:])
    normalize(dragon, lib, compiler, work)
    # Patch the separate KI decoder only after building the stock SDK.
    for folder, patch in zip((root / "src/tiny3d", dragon / "src/video/pl_mpeg"), patches):
        subprocess.run(
            ["/usr/bin/patch", "-s", "-f", "-F", "0", "-p1", "-i", patch], cwd=folder, check=True
        )


def inventory(root):
    files = {}
    for path in sorted(root.rglob("*")):
        if path.is_symlink():
            files[str(path.relative_to(root))] = str(path.readlink())
        elif path.is_file() and path != root / "receipt.json":
            files[str(path.relative_to(root))] = digest(path)
    return files


def prepare(bundle, cache, offline):
    cache = cache.resolve()
    if any(c.isspace() for c in str(cache)):
        raise ValueError("Choose a --cache path without spaces.")
    source = bundle / "source"
    pins = dict(line.split() for line in (source / "tools/ci/n64-sdk.txt").read_text().splitlines())
    patches = [source / "platform/n64/third_party" / name for name in PATCHES]
    # The cache links to this kit's host tools. Moving it requires fresh links.
    inputs = [str(bundle), pins, digest(Path(__file__)), *map(digest, patches)]
    key = hashlib.sha256(json.dumps(inputs).encode()).hexdigest()[:20]
    root = cache / key
    if root.exists():
        receipt = root / "receipt.json"
        if (
            not receipt.is_file()
            or json.loads(receipt.read_text()) != inventory(root)
            or digest(root / "sdk/mips64-elf/lib/libdragon.a") != LIBDRAGON
        ):
            raise ValueError(f"Damaged SDK cache at {root}. Choose a new --cache directory.")
        print("Using cached N64 SDK", flush=True)
    else:
        if offline:
            raise ValueError("No cached SDK. Run ki-build --setup without --offline first.")
        cache.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=cache) as staging:
            work = Path(staging)
            candidate = work / "sdk-root"
            install(bundle, candidate, work, pins, patches)
            (candidate / "receipt.json").write_text(json.dumps(inventory(candidate), indent=2))
            candidate.rename(root)
    return root
