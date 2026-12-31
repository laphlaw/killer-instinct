"""Prepare the Windows x64 tools, then use the shared native build pipeline."""

import hashlib
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
from pathlib import Path

HERE = Path(__file__).resolve().parent
LOCK = HERE / "downloads.lock"


def verify(path, expected, name):
    with path.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != expected:
            raise ValueError(f"SHA-256 mismatch for {name}. Refusing to use it.")


def fetch(downloads, digest, url, offline):
    name = url.rsplit("/", 1)[1]
    path = downloads / digest
    if path.exists():
        verify(path, digest, name)
    elif offline:
        raise ValueError(f"Missing {name}. Run ki-build.cmd --setup online first.")
    else:
        print(f"Downloading {name}\n", end="")
        with tempfile.TemporaryDirectory(dir=downloads) as tmp:
            part = Path(tmp) / "download"
            subprocess.run(
                [
                    Path(os.environ["SystemRoot"]) / "System32/curl.exe",
                    "-q",
                    "-fsSL",
                    "--proto",
                    "=https",
                    "--retry",
                    "3",
                    "--connect-timeout",
                    "20",
                    "--max-time",
                    "600",
                    "-o",
                    part,
                    url,
                ],
                check=True,
            )
            verify(part, digest, name)
            try:
                part.rename(path)
            except FileExistsError:
                verify(path, digest, name)
    return name, path


def environment(run, host):
    system = Path(os.environ["SystemRoot"])
    paths = [
        run / "tools",
        host / "tools",
        host / "msys64/ucrt64/bin",
        host / "msys64/usr/bin",
        system / "System32",
        system,
    ]
    return {
        "PATH": os.pathsep.join(map(str, paths)),
        "SYSTEMROOT": str(system),
        "WINDIR": str(system),
        "COMSPEC": str(system / "System32/cmd.exe"),
        "PATHEXT": ".COM;.EXE;.BAT;.CMD",
        "MSYSTEM": "UCRT64",
        "OS": "Windows_NT",
        # PowerShell checked this before starting Python. platform.machine()
        # falls back to it when a Windows management query times out.
        "PROCESSOR_ARCHITECTURE": os.environ["PROCESSOR_ARCHITECTURE"],
        "HOME": str(run),
        "USERPROFILE": str(run),
        "TEMP": str(run),
        "TMP": str(run),
        "PYTHONNOUSERSITE": "1",
        "PYTHONUTF8": "1",
        "GIT_CONFIG_NOSYSTEM": "1",
    }


def install(stage, files, run, revisions):
    print("Extracting verified Windows tools and N64 GCC 16.2.0")
    tools = stage / "tools"
    tools.mkdir(parents=True)
    dist = stage / "dist"
    dist.mkdir()
    msys = stage / "msys64"
    env = environment(run, stage)
    with tarfile.open(files["msys2-base-x86_64-20261216.tar.zst"]) as archive:
        archive.extractall(stage, filter="data")
    # libdragon queries the local msys2-runtime install date with pacman -Qi.
    # No repositories are needed. The portable base has no initialized keyring.
    (msys / "etc/pacman.conf").write_bytes(b"[options]\nSigLevel = Required\n")

    def unpack(package, *options):
        subprocess.run(
            [msys / "usr/bin/bsdtar.exe", "-xf", os.path.relpath(package, stage), *options],
            env=env,
            cwd=stage,
            check=True,
        )

    for name, package in files.items():
        if name.endswith(".whl") or name in revisions:
            # Only the pinned wheels and SDK archives are visible to pip and the SDK builder.
            shutil.copyfile(package, dist / name)
        elif name.endswith(".pkg.tar.zst"):
            if name.endswith("-lz4-1.10.0-1-any.pkg.tar.zst"):
                unpack(package, "-C", "tools", "--strip-components", "2", "ucrt64/bin/liblz4.dll")
            else:
                unpack(
                    package,
                    "-C",
                    "msys64",
                    "--exclude=.BUILDINFO",
                    "--exclude=.MTREE",
                    "--exclude=.PKGINFO",
                    "--exclude=.INSTALL",
                )
    unpack(files["mame0285b_x64.exe"], "-C", "tools", "chdman.exe")
    unpack(
        files["zstd-v1.5.7-win64.zip"],
        "-C",
        "tools",
        "--strip-components",
        "2",
        "zstd-v1.5.7-win64/dll/libzstd.dll",
    )
    unpack(
        files["ffmpeg-8.0.1-essentials_build.zip"],
        "-C",
        "tools",
        "--strip-components",
        "2",
        "ffmpeg-8.0.1-essentials_build/bin/ffmpeg.exe",
    )
    print("Installing precompiled N64 GCC 16.2.0 in the private cache")
    with zipfile.ZipFile(files["gcc-toolchain-mips64-win64.zip"]) as archive:
        archive.extractall(stage)
    # Recursive Make needs MSYS path handling. GCC's zip includes a conflicting native Make.
    (stage / "bin/make.exe").rename(stage / "bin/toolchain-make.exe")
    shutil.copyfile(msys / "usr/bin/bsdtar.exe", tools / "tar.exe")
    (tools / "shasum").write_bytes(
        b'#!/bin/sh\n[ "$#" = 3 ] && [ "$1" = -a ] && [ "$2" = 256 ] || exit 2\n'
        b'exec sha256sum "$3"\n'
    )


def build_paths(args, stack, program_data):
    """Keep Make's paths space-free, even when the Windows profile has spaces."""
    cache = args.cache.resolve()
    args.cache = cache
    if not any(c.isspace() for c in str(cache) + str(HERE)):
        return

    # Python 3.14 creates temporary directories with a private Windows ACL.
    # Only the disposable working tree lives here. The persistent cache stays
    # in its requested location, exposed through a short-lived junction.
    if any(c.isspace() for c in str(program_data)):
        raise ValueError("Windows needs a ProgramData directory without spaces.")
    work = Path(stack.enter_context(tempfile.TemporaryDirectory(prefix="ki-", dir=program_data)))
    args.work_parent = work
    if any(c.isspace() for c in str(cache)):
        import _winapi

        alias = work / "cache"
        _winapi.CreateJunction(str(cache), str(alias))
        stack.callback(alias.rmdir)
        args.cache = alias


def prepare(args):
    import native_setup

    run = Path(sys.executable).parent.parent
    base = args.cache / "windows-x86_64"
    # The first entry is the interpreter already verified by PowerShell.
    entries = LOCK.read_text().splitlines()[1:]
    print("Checking pinned Windows downloads")
    with ThreadPoolExecutor(6) as pool:
        files = dict(
            pool.map(lambda line: fetch(base / "downloads", *line.split(), args.offline), entries)
        )
    version = native_setup.key(LOCK.read_text(), Path(__file__).read_text())
    print("Verifying Windows tools")
    host = native_setup.cached(
        base / version,
        "Windows tools",
        args.offline,
        lambda stage: install(stage, files, run, native_setup.setup_n64.SOURCES.values()),
    )
    os.environ.update(environment(run, host))
    args.cache = args.cache / version
    args.toolchain = host
    args.dist = host / "dist"


if __name__ == "__main__":
    elapsed = int(sys.argv.pop(1)) / 1000
    program_data = Path(os.environ["ProgramData"]).resolve()
    run = Path(sys.executable).parent.parent
    env = environment(run, run)
    os.environ.clear()
    os.environ.update(env)
    sys.path.insert(0, str(HERE.parent))
    import native_build

    with ExitStack() as stack:

        def prepare_host(args):
            build_paths(args, stack, program_data)
            prepare(args)

        native_build.main(prepare_host=prepare_host, bootstrap_seconds=elapsed)
