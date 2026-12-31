"""Prepare a checkout's native build tools in a private, versioned cache."""

import ast
import hashlib
import importlib.util
import json
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import time
from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path

import native_helpers
import native_sdk

from tools import setup_n64
from tools.assets import setup as asset_setup

ROOT = native_helpers.ROOT
LINUX_DIST = Path("/dist")
GCC16_LIBDRAGON = "9c9062e199f00de86330f3e63e0cbafa9c7c29ba0eef99da5d9e051a5a14a66f"
RECIPE = Path(__file__).parent / "toolchain"
TOOLS = "mkasset mkdfs n64dso n64dso-extern n64dso-msym n64elfcompress n64sym n64tool ed64romconfig"


@dataclass(frozen=True)
class Installation:
    sdk: Path
    compiler: Path
    helpers: Path
    wheels: Path
    make_flags: tuple[str, ...] = ()
    media_bin: Path | None = None


def host():
    system = platform.system()
    machine = platform.machine().lower()
    cpu = {"amd64": "x86_64", "aarch64": "arm64"}.get(machine, machine)
    if system.startswith(("MSYS", "MINGW")):
        system = "Windows"
    if system not in {"Darwin", "Linux", "Windows"} or cpu not in {"arm64", "x86_64"}:
        raise ValueError(f"Unsupported build host: {system} {cpu}")
    return system, cpu


def uses_gcc16(prefix, system):
    gcc = prefix / ("bin/mips64-elf-gcc.exe" if system == "Windows" else "bin/mips64-elf-gcc")
    return gcc.is_file() and setup_n64.output(gcc, "-dumpfullversion") == "16.2.0"


def check(args):
    """Report prerequisites together, before a potentially long source build."""
    system, cpu = host()
    print(f"Build host: {system} {cpu}", flush=True)
    isolated = (system, cpu) == ("Linux", "x86_64")
    if isolated and (
        args.toolchain or os.environ.get("KI_LINUX_SANDBOX") != "1" or not LINUX_DIST.is_dir()
    ):
        raise ValueError("Use ./ki-build to launch the isolated Linux tools.")
    # On Mac the private encoder may not exist until after the host check.
    problems = (
        asset_setup.check_tools((), check_ffmpeg=False)
        if system == "Darwin"
        else asset_setup.check_tools(())
    )
    tools = ["git", "tar", "bash", "curl", "patch", "cc", "c++", "install", "shasum"]
    if system == "Darwin":
        tools += ["brew", "gmake", "pkg-config", "otool"]
        if cpu == "arm64" and not args.toolchain:
            tools += [
                "gsed",
                "makeinfo",
                "clang",
                "clang++",
                "codesign",
                "install_name_tool",
                "otool",
                "lipo",
            ]
        elif not args.toolchain:
            tools += ["makeinfo", "gsed", "clang", "clang++"]
    elif system == "Windows":
        if getattr(args, "dist", None):
            # MSYS Make runs a shell script that Windows shutil.which cannot see.
            tools.remove("shasum")
            tools.extend(("sha256sum", "chdman"))
            if not (args.toolchain / "tools/shasum").is_file():
                problems.append("Missing MSYS shasum script.")
        if os.environ.get("MSYSTEM") != "UCRT64":
            problems.append("Use an MSYS2 UCRT64 shell for the experimental Windows build.")
        if not args.toolchain:
            problems.append(
                "Windows needs --toolchain DIR with native mips64-elf GCC 14.2.0 or 16.2.0."
            )
    elif isolated:
        tools.remove("curl")
        tools.append("chdman")
    elif not args.toolchain:
        tools += ["makeinfo", "bzip2", "m4"]
    missing = [tool for tool in tools if not shutil.which(tool)]
    if missing:
        problems.append("Missing tools: " + ", ".join(missing))
    if not problems:
        probe = subprocess.run(
            [sys.executable, ROOT / "platform/n64/tools/packaging/compression_libs.py"],
            check=False,
            env=native_helpers.host_environment(),
            capture_output=True,
            text=True,
        )
        if probe.returncode:
            problems.append(probe.stderr.strip() or "Cannot load LZ4 and Zstandard.")
    modules = ["venv", "ensurepip"]
    if not isolated:
        modules.append("pip")
    for name in modules:
        if importlib.util.find_spec(name) is None:
            problems.append(f"Install the Python {name} module.")
    for path in (getattr(args, "work_parent", ROOT), args.cache, args.toolchain):
        if path and any(c.isspace() for c in str(build_path(path, args))):
            problems.append("Keep the checkout, cache and compiler in paths without spaces.")
            break
    if not shutil.which("chdman"):
        print("CHD input requires chdman. An extracted disk works without it.")
    if problems:
        raise ValueError("\n".join([*problems, "See docs/native-builder.md."]))
    # Validate the checkout or verified release before a long compiler build.
    native_helpers.revision()
    if args.toolchain:
        prefix = build_path(args.toolchain, args)
        if uses_gcc16(prefix, system):
            setup_n64.check_toolchain(prefix, gcc_version="16.2.0", binutils_version="2.45")
        else:
            setup_n64.check_toolchain(prefix)
    return system, cpu


def build_path(path, args):
    # Resolving a temporary Windows junction would put spaces back into Make.
    return path.absolute() if hasattr(args, "work_parent") else path.resolve()


def key(*inputs):
    return hashlib.sha256(json.dumps(inputs).encode()).hexdigest()[:16]


@contextmanager
def install_lock(dest):
    # The OS releases the lock on close, including when a build is cancelled.
    if os.name == "nt":
        import msvcrt

        path = dest.with_name(dest.name + ".lock")
        fd = os.open(path, os.O_CREAT | os.O_RDWR | os.O_TEMPORARY)
        with os.fdopen(fd, "r+b") as lock:
            while True:
                try:
                    msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
                    break
                except PermissionError:
                    time.sleep(0.25)
            yield
    else:
        import fcntl

        fd = os.open(dest.parent, os.O_RDONLY)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX)
            yield
        finally:
            os.close(fd)


def cached(dest, label, offline, create):
    if not dest.exists():
        if offline:
            raise ValueError(
                f"Missing cached {label}. Run ki-build --setup without --offline first."
            )
        dest.parent.mkdir(parents=True, exist_ok=True)
        with install_lock(dest):
            if not dest.exists():
                with tempfile.TemporaryDirectory(dir=dest.parent) as temp:
                    stage = Path(temp) / "stage"
                    create(stage)
                    receipt = stage / "receipt.json"
                    receipt.write_text(json.dumps(native_sdk.inventory(stage), indent=2))
                    stage.rename(dest)
                return dest
    # Another launcher may have finished installing while we waited.
    receipt = dest / "receipt.json"
    try:
        recorded = json.loads(receipt.read_text())
    except (ValueError, FileNotFoundError):
        recorded = None
    if recorded is None or recorded != native_sdk.inventory(dest):
        raise ValueError(f"Damaged {label} cache at {dest}. Choose another --cache directory.")
    print(f"Using cached {label}", flush=True)
    return dest


MAC_MEDIA = Path(__file__).parent / "macos/ffmpeg.sh"


def build_mac_media(dest):
    print("Building private FFmpeg 8.0.1 and x264 r3222…", flush=True)
    work = dest.parent
    log = work.parent / "ffmpeg-build.log"
    with log.open("w") as stream:
        result = subprocess.run(
            ["/bin/bash", MAC_MEDIA, shutil.which("gmake"), shutil.which("pkg-config")],
            cwd=work,
            env={"PATH": "/usr/bin:/bin", "HOME": str(work), "TMPDIR": str(work)},
            stdout=stream,
            stderr=subprocess.STDOUT,
            check=False,
        )
    if result.returncode:
        raise RuntimeError(f"FFmpeg setup failed. See {log}")
    dest.mkdir()
    shutil.copy2(work / "ffmpeg/ffmpeg", dest / "ffmpeg")
    problems = asset_setup.check_media_tool(str(dest / "ffmpeg"))
    if problems:
        raise ValueError("\n".join(problems))


def mac_media(cache, offline):
    version = native_helpers.digest(MAC_MEDIA)[:16]
    path = cached(cache / f"ffmpeg-{version}", "FFmpeg", offline, build_mac_media)
    if not os.access(path / "ffmpeg", os.X_OK):
        raise ValueError("Cached FFmpeg is not executable. Choose another --cache directory.")
    return path


def mac_compiler(dest):
    from toolchain import package

    print("Downloading verified GCC, Binutils, Newlib and math library sources", flush=True)
    # The relocation recipe expects an eight-character suffix and a neutral build prefix.
    with tempfile.TemporaryDirectory(prefix="n64-gcc.", dir="/private/tmp") as folder:
        work = Path(folder)
        downloads = work / "distfiles"
        subprocess.run([sys.executable, RECIPE / "fetch.py", downloads], check=True)
        log = dest.parent.parent / "gcc-build.log"
        print(f"Compiling N64 GCC 16.2.0. This takes several minutes. Log: {log}", flush=True)
        with log.open("w") as stream:
            subprocess.run(
                ["/bin/bash", RECIPE / "build.sh", downloads],
                cwd=work,
                env={"PATH": "/usr/bin:/bin", "WORK": str(work)},
                stdout=stream,
                stderr=subprocess.STDOUT,
                check=True,
            )
        package.binaries(work, dest)
        subprocess.run(["/bin/bash", RECIPE / "smoke.sh", dest], check=True)


# Before and after the formatting pass in 32ad54d, the same recipe had two
# byte-based keys. Keep existing prefixes in place since SDKs depend on the path.
MAC_GCC_LEGACY = {"d7b3cd9a9482e702": ("914a3711fcf3164e", "e42ffe560e7f8cb2")}


def mac_compiler_cache(cache):
    # fetch.py splits each source line into fields. Keep shell scripts byte-exact
    # because they embed C source in heredocs where whitespace can matter.
    version = key(
        [line.split() for line in (RECIPE / "sources.txt").read_text().splitlines()],
        native_helpers.digest(RECIPE / "build.sh"),
        ast.dump(ast.parse((RECIPE / "package.py").read_bytes())),
        native_helpers.digest(RECIPE / "smoke.sh"),
    )
    dest = cache / f"gcc-{version}"
    if not dest.exists():
        for legacy in MAC_GCC_LEGACY.get(version, ()):
            previous = cache / f"gcc-{legacy}"
            if previous.exists():
                return previous
    return dest


def compiler(cache, system, cpu, args):
    if (system, cpu) == ("Linux", "x86_64"):
        prefix = Path("/opt/libdragon")
        setup_n64.check_toolchain(prefix, gcc_version="16.2.0", binutils_version="2.45")
        return prefix
    if args.toolchain:
        # The explicit prefix already passed the host check.
        return build_path(args.toolchain, args)
    if system == "Darwin" and cpu == "arm64":
        prefix = cached(mac_compiler_cache(cache), "N64 compiler", args.offline, mac_compiler)
        setup_n64.check_toolchain(prefix, gcc_version="16.2.0", binutils_version="2.45")
    elif system in ("Linux", "Darwin"):
        version = key(native_helpers.digest(ROOT / "tools/ci/n64-toolchain.sha256"))
        prefix = cached(
            cache / f"gcc-{version}",
            "N64 compiler",
            args.offline,
            lambda dest: setup_n64.build_toolchain(dest, min(os.cpu_count() or 1, 8)),
        )
        setup_n64.check_toolchain(prefix)
    else:
        raise ValueError("This host requires --toolchain DIR.")
    return prefix


def build_sdk(dest, prefix, make, *, isolated=False, dist=None, expected=native_sdk.LIBDRAGON):
    if isolated:
        dist = LINUX_DIST
    for repo in native_sdk.ARCHIVES:
        revision = setup_n64.SOURCES[repo]
        target = dest / "src" / repo.split("/")[1]
        if dist:
            native_sdk.unpack(
                dist / revision, target, revision, native_sdk.ARCHIVES[repo], host_tools=True
            )
        else:
            native_sdk.fetch(repo, revision, dest.parent, target, host_tools=True)
    dragon = dest / "src/libdragon"
    sdk = dest / "sdk"
    lib = sdk / "mips64-elf/lib"
    lib.mkdir(parents=True)
    shutil.copyfile(dragon / "rsp.ld", lib / "rsp.ld")
    env = native_helpers.host_environment()
    env.update(
        N64_INST=sdk.as_posix(),
        N64_GCCPREFIX=prefix.as_posix(),
        PATH=str(prefix / "bin") + os.pathsep + env["PATH"],
    )
    print("Building pinned libdragon and native ROM utilities", flush=True)
    subprocess.run([make, "-j4", "install"], cwd=dragon, env=env, check=True)
    subprocess.run(
        [make, "-j4", *(name + "-install" for name in TOOLS.split())],
        cwd=dragon / "tools",
        env=env,
        check=True,
    )
    setup_n64.check_sdk(sdk)
    native_sdk.normalize(dragon, lib, prefix / "bin", dest.parent, expected=expected)


def download_wheels(dest):
    subprocess.run(
        [
            sys.executable,
            "-m",
            "pip",
            "--isolated",
            "download",
            "--no-cache-dir",
            "--disable-pip-version-check",
            "--only-binary=:all:",
            "--no-deps",
            "-r",
            ROOT / "tools/assets/requirements.txt",
            "-d",
            dest,
        ],
        check=True,
    )


def prepare(args):
    system, cpu = check(args)
    cache = build_path(args.cache, args) / f"{system.lower()}-{cpu}"
    make = shutil.which("gmake") or shutil.which("make")
    media_bin = mac_media(cache, args.offline) if system == "Darwin" else None
    prefix = compiler(cache, system, cpu, args)
    dist = getattr(args, "dist", None)
    isolated = (system, cpu) == ("Linux", "x86_64")
    gcc16 = isolated or uses_gcc16(prefix, system)
    expected = GCC16_LIBDRAGON if gcc16 else native_sdk.LIBDRAGON
    sdk_key = key(str(prefix.resolve()), setup_n64.SOURCES, native_sdk.ARCHIVES, expected, TOOLS)
    sdk = cached(
        cache / f"sdk-{sdk_key}",
        "N64 SDK",
        args.offline,
        lambda dest: build_sdk(dest, prefix, make, isolated=isolated, dist=dist, expected=expected),
    )
    flags = ()
    if gcc16:
        # GCC 16 otherwise leaves only 20,784 bytes free at boot, below the 28 KiB floor.
        flags = ("--eval=movie_zstd.o: OBJECT_OPT := -Os",)
    if system == "Windows":
        # Keep forward slashes through local_config and recursive MSYS Make.
        # The Tiny3D recipe uses this path in shell commands.
        flags += (f"N64_SDK_ROOT={sdk.as_posix()}",)
    if isolated:
        wheels = LINUX_DIST
    elif dist:
        wheels = dist
    else:
        wheel_key = key(
            sys.implementation.cache_tag,
            native_helpers.digest(ROOT / "tools/assets/requirements.txt"),
        )
        wheels = cached(
            cache / f"wheels-{wheel_key}", "Python packages", args.offline, download_wheels
        )
    commit = native_helpers.revision()
    helpers = cached(
        cache / f"helpers-{commit}",
        "KI helpers",
        args.offline,
        lambda dest: native_helpers.prepare(
            dest, sdk=sdk, work_parent=getattr(args, "work_parent", None)
        ),
    )
    native_helpers.verify(helpers, commit, sdk=sdk)
    return Installation(sdk, prefix, helpers, wheels, flags, media_bin)
