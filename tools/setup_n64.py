#!/usr/bin/env python3
"""Install the N64 tools used by the game, keeping existing installations intact."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

CI = Path(__file__).resolve().parent / "ci"
SOURCES = dict(line.split() for line in (CI / "n64-sdk.txt").read_text().splitlines())


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def output(*args):
    return subprocess.check_output(args, text=True).strip()


def download(folder, digest, urls):
    target = folder / Path(urls[0]).name
    print(f"Downloading {target.name}", flush=True)
    for url in urls:
        try:
            run("curl", "-fsSL", "--retry", "2", "--connect-timeout", "30", "-o", target, url)
        except subprocess.CalledProcessError:
            continue
        with target.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() == digest:
                return
        raise RuntimeError(f"SHA-256 mismatch for {target.name}")
    raise RuntimeError(f"Could not download {target.name}")


def build_toolchain(prefix, jobs):
    with TemporaryDirectory(dir=prefix.parent) as temp:
        work = Path(temp)
        for line in (CI / "n64-toolchain.sha256").read_text().splitlines():
            digest, *urls = line.split()
            download(work, digest, urls)

        # The pinned script uses local archives when present. Keep its build and
        # installation private until all compiler stages have succeeded.
        install = work / "toolchain"
        env = dict(
            os.environ,
            BUILD_PATH=str(work),
            DOWNLOAD_PATH=str(work),
            N64_INST=str(install),
            JOBS=str(jobs),
        )
        # Do not let cross-build overrides request extra, unverified sources.
        for key in ("N64_BUILD", "N64_HOST", "N64_TARGET", "ZLIB_V", "MAKE_V"):
            env.pop(key, None)
        if sys.platform == "darwin":
            make = Path(output("brew", "--prefix", "make")) / "libexec/gnubin"
            env["PATH"] = f"{make}:{env['PATH']}"
        print("Building the N64 cross-compiler. This can take a while.", flush=True)
        run("bash", work / "build-toolchain.sh", cwd=work, env=env)
        check_toolchain(install)
        install.rename(prefix)


def check_toolchain(prefix, *, gcc_version="14.2.0", binutils_version="2.44"):
    suffix = ".exe" if os.name == "nt" else ""
    gcc = prefix / f"bin/mips64-elf-gcc{suffix}"
    newlib = prefix / "mips64-elf/include/_newlib_version.h"
    if (
        not gcc.is_file()
        or output(gcc, "-dumpmachine") != "mips64-elf"
        or output(gcc, "-dumpfullversion") != gcc_version
        or not (prefix / f"bin/mips64-elf-g++{suffix}").is_file()
        or not (prefix / "mips64-elf/lib/libc.a").is_file()
        or not newlib.is_file()
        or '#define _NEWLIB_VERSION "4.4.0"' not in newlib.read_text()
        or not output(prefix / f"bin/mips64-elf-ld{suffix}", "--version")
        .splitlines()[0]
        .endswith(" " + binutils_version)
    ):
        raise RuntimeError(
            f"Expected N64 GCC {gcc_version}, binutils {binutils_version} and newlib 4.4.0 in {prefix}"
        )


def check_sdk(sdk):
    version = sdk / "mips64-elf/include/libdragon.version"
    files = (
        "include/n64.mk",
        "mips64-elf/lib/libdragon.a",
        "mips64-elf/lib/libdragonsys.a",
        "bin/n64tool",
        "bin/n64sym",
        "bin/n64dso",
        "bin/n64dso-extern",
        "bin/n64dso-msym",
        "bin/n64elfcompress",
        "bin/mkdfs",
        "bin/ed64romconfig",
    )
    metadata = json.loads(version.read_text()) if version.is_file() else {}
    if os.name == "nt":
        files = tuple(name + ".exe" if name.startswith("bin/") else name for name in files)
    if (
        not all((sdk / name).is_file() for name in files)
        or metadata.get("dirty")
        or metadata.get("hash") != SOURCES["n64brew/libdragon"]
    ):
        raise RuntimeError(f"Missing tools or wrong libdragon version in {sdk}")


def checkout(repo, commit, dest):
    if dest.exists() or dest.is_symlink():
        if (
            not (dest / ".git").exists()
            or output("git", "-C", dest, "rev-parse", "HEAD") != commit
            or output("git", "-C", dest, "status", "--porcelain", "--untracked-files=no")
        ):
            raise RuntimeError(f"Expected a clean checkout of {repo} at {commit} in {dest}")
        print(f"Reusing {dest}")
        return
    dest.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=dest.parent) as temp:
        src = Path(temp) / dest.name
        print(f"Fetching {repo} at {commit}", flush=True)
        run("git", "init", "-q", src)
        run("git", "remote", "add", "origin", f"https://github.com/{repo}.git", cwd=src)
        run("git", "fetch", "-q", "--depth=1", "origin", commit, cwd=src)
        run("git", "checkout", "-q", "--detach", commit, cwd=src)
        src.rename(dest)


def build_sdk(source, sdk, prefix, jobs):
    # Build in a disposable clone so existing source trees keep their build files.
    with TemporaryDirectory(dir=sdk.parent) as temp:
        work = Path(temp)
        src = work / "libdragon"
        run("git", "clone", "-q", "--no-hardlinks", source, src)
        install = work / "sdk"
        env = dict(os.environ, N64_INST=str(install), N64_GCCPREFIX=str(prefix))
        make = shutil.which("gmake") or "make"
        for targets in [("install-mk",), ("libdragon", "tools"), ("install", "tools-install")]:
            run(make, f"-j{jobs}", *targets, cwd=src, env=env)
        check_sdk(install)
        install.rename(sdk)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-j", "--jobs", type=int, default=min(8, os.cpu_count() or 1))
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("jobs must be positive")
    root = Path(os.environ.get("N64_SDK_ROOT", Path.home() / ".local/share/libdragon"))
    if not root.is_absolute() or any(c.isspace() for c in str(root)):
        parser.error("N64_SDK_ROOT must be an absolute path without spaces")
    prefix, sdk = root / "toolchain", root / "sdk"
    if sys.version_info < (3, 12):
        parser.error("use Python 3.12 or newer")
    if not prefix.exists():
        tools = ["bash", "curl", "tar", "cc", "c++", "patch", "make"]
        if sys.platform == "darwin":
            tools.extend(["brew", "gmake"])
        missing = [tool for tool in tools if not shutil.which(tool)]
        if missing:
            parser.error(f"install {', '.join(missing)} first. See platform/n64/setup.md")
    root.mkdir(parents=True, exist_ok=True)
    if prefix.exists() or prefix.is_symlink():
        check_toolchain(prefix)
        print(f"Reusing {prefix}")
    if sdk.exists() or sdk.is_symlink():
        check_sdk(sdk)
        print(f"Reusing {sdk}")
    for repo, commit in SOURCES.items():
        checkout(repo, commit, root / "src" / Path(repo).name)
    if not prefix.exists():
        build_toolchain(prefix, args.jobs)
    if not sdk.exists():
        build_sdk(root / "src/libdragon", sdk, prefix, args.jobs)
    print(f"N64 SDK ready in {root}")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(
            f"N64 setup failed. {exc}\nTo install separately, set N64_SDK_ROOT to a new directory."
        )
