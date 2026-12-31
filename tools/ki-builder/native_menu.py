"""Build the optional v0.4.0 SummerCart menu with its own temporary SDK."""

import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tarfile

import builder_source
import native_helpers
import native_sdk

HERE = Path(__file__).parent / "menu"
REVISION = "1933f3efe74a3169b1cf3f5859ea22a97b84046c"
# Hash file names and contents, independent of host tar headers and Git EOL settings.
CODE_SHA256 = "68b5ab44ac085e326b99b529d3805bce7d72a5be2edb2bedea5c52ec6049ceaf"
TOOLS = "n64tool n64metadata n64sym n64elfcompress ed64romconfig"
LIBRARIES = {
    "libspng": {"spng/spng.c", "spng/spng.h"},
    "minimp3": {"minimp3.h", "minimp3_ex.h"},
    "dr_libs": {"dr_flac.h"},
    "miniz": {
        "miniz.c",
        "miniz.h",
        "miniz_common.h",
        "miniz_tdef.c",
        "miniz_tdef.h",
        "miniz_tinfl.c",
        "miniz_tinfl.h",
        "miniz_zip.c",
        "miniz_zip.h",
    },
}


def unpack_code(archive, root):
    files = {}
    with tarfile.open(archive, "r:") as tar:
        for item in tar:
            if item.isdir() or Path(item.name).name.startswith("._"):
                continue
            if not item.isfile() or item.name in files:
                raise ValueError("Invalid SummerCart64 menu source")
            files[item.name] = tar.extractfile(item).read().replace(b"\r\n", b"\n")
    digest = hashlib.sha256()
    for name, data in sorted(files.items()):
        digest.update(name.encode() + b"\0" + hashlib.sha256(data).digest())
    if digest.hexdigest() != CODE_SHA256:
        raise ValueError("SummerCart64 menu source failed verification.")
    for name, data in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def sources(cache, root):
    unpack_code(cache / f"{REVISION}.tar", root)
    filesystem = builder_source.verified_menu_filesystem(
        (cache / builder_source.MENU_SHA256).read_bytes()
    )
    for line in (HERE / "downloads.lock").read_text().splitlines()[1:]:
        expected, url = line.split()
        archive = cache / expected
        repo, _, revision = url.rsplit("/", 3)[1:]
        if repo == "realitydevkit":
            native_sdk.unpack(archive, root / "libdragon", revision, expected, host_tools=True)
            continue
        if native_helpers.digest(archive) != expected:
            raise ValueError(f"SHA-256 mismatch for {repo}")
        with tarfile.open(archive, "r:gz") as tar:
            for name in LIBRARIES[repo]:
                item = tar.getmember(f"{repo}-{revision}/{name}")
                if not item.isfile():
                    raise ValueError(f"Invalid menu library entry {name}")
                dest = root / "src/libs" / repo / name
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(tar.extractfile(item).read())
    return filesystem


def compile_menu(root, compiler, filesystem):
    sdk = root / "sdk"
    dragon = root / "libdragon"
    lib = sdk / "mips64-elf/lib"
    lib.mkdir(parents=True)
    shutil.copyfile(dragon / "rsp.ld", lib / "rsp.ld")
    (root / "build").mkdir()
    (root / "output").mkdir()
    (root / "build/N64FlashcartMenu.dfs").write_bytes(filesystem)
    env = native_helpers.host_environment()
    env.update(
        N64_INST=sdk.as_posix(),
        N64_GCCPREFIX=compiler.as_posix(),
        PATH=str(compiler / "bin") + os.pathsep + env["PATH"],
    )
    make = shutil.which("gmake") or "make"

    def run(folder, *args):
        # The game progress parser also recognizes libdragon's compiler output.
        # Keep these separate so the menu cannot report a nearly finished game.
        result = subprocess.run(
            [make, "-j4", *args],
            cwd=folder,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
        )
        if result.returncode:
            raise RuntimeError("SummerCart64 menu build failed.\n" + result.stdout[-3000:])

    print("Compiling patched SummerCart64 menu", flush=True)
    run(dragon, "install")
    run(dragon / "tools", "install", f"TOOLS={TOOLS}")
    run(
        root,
        "sc64",
        "FILESYSTEM=",
        "MENU_VERSION=0.4.0",
        'BUILD_TIMESTAMP="HSync fix"',
        f"N64_CXX={compiler.as_posix()}/bin/mips64-elf-g++ -L{lib.as_posix()}",
    )
    menu = root / "output/sc64menu.n64"
    data = menu.read_bytes()
    if not data.startswith(b"\x80\x37\x12\x40") or filesystem not in data:
        raise ValueError("Patched SummerCart64 menu failed verification.")
    return menu


def build(args, compiler, work):
    print("Preparing patched SummerCart64 menu v0.4.0", flush=True)
    if os.environ.get("KI_LINUX_SANDBOX") == "1":
        cache = Path("/dist/menu")
    else:
        cache = args.cache.absolute() / "menu"
        subprocess.run(
            [
                "bash",
                "-p",
                (HERE / "fetch.sh").as_posix(),
                cache.as_posix(),
                str(int(args.offline)),
            ],
            env=native_helpers.host_environment(),
            check=True,
        )
    root = work / "menu"
    try:
        filesystem = sources(cache, root)
    except (tarfile.TarError, EOFError, KeyError) as exc:
        raise ValueError(
            f"Damaged menu archive in {cache}. Choose another --cache directory."
        ) from exc
    return compile_menu(root, compiler, filesystem)
