"""Prepare and verify native host programs independently of game assets."""

import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[2]
MOVIES = ("versus", "victory", "eyedol-victory", "attract", "ending")
PROGRAMS = ("dcs_streams", "render_dcs_cue", "export-fall", *[f"decode-{kind}" for kind in MOVIES])
if os.name == "nt":
    PROGRAMS = tuple(name + ".exe" for name in PROGRAMS)
LIBRARY = "sdk-lz4.dylib" if sys.platform == "darwin" else "sdk-lz4.so"
SDK_FILES = ("lz4_compress.c", "lz4/lz4.c", "lz4/lz4.h", "lz4/lz4hc.c", "lz4/lz4hc.h")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def sdk_common():
    sdk = Path(os.environ.get("N64_SDK_ROOT", Path.home() / ".local/share/libdragon"))
    return sdk / "src/libdragon/tools/common"


def host_environment():
    names = (
        "PATH",
        "HOME",
        "TMPDIR",
        "TEMP",
        "TMP",
        "SYSTEMROOT",
        "WINDIR",
        "COMSPEC",
        "PATHEXT",
        "USERPROFILE",
        "MSYSTEM",
        "MINGW_PREFIX",
        "OS",
        "PROCESSOR_ARCHITECTURE",
    )
    return {name: os.environ[name] for name in names if name in os.environ}


def identities(folder, revision, sdk=None):
    common = sdk / "src/libdragon/tools/common" if sdk else sdk_common()
    return {
        "revision": revision,
        "platform": sys.platform,
        "machine": platform.machine(),
        "files": {name: digest(folder / name) for name in (*PROGRAMS, LIBRARY)},
        "sdk": {name: digest(common / name) for name in SDK_FILES},
    }


def verify(folder, revision, sdk=None):
    try:
        manifest = json.loads((folder / "manifest.json").read_text())
        compiler = manifest.pop("compiler")
        if not compiler or manifest != identities(folder, revision, sdk):
            raise ValueError("wrong revision, SDK, architecture or helper checksum")
        if not all(os.access(folder / name, os.X_OK) for name in PROGRAMS):
            raise ValueError("helper is not executable")
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as exc:
        raise ValueError(
            f"Prepare helpers with python3 tools/ki-builder/native_helpers.py ({exc})"
        ) from exc


def compile_programs(folder, work):
    # Only import decoder code from the exported commit, never from a private build.
    tools = ROOT / "platform/n64/tools"
    sys.path[:0] = [str(tools), str(tools / "packaging")]
    import build_movie_cache as movies
    import build_fall_cache as falls
    import build_playable_assets as assets

    cc = os.environ.get("CC", "cc")
    cxx = os.environ.get("CXX", "c++")
    flags = ["-O2", "-DKI_FRAME_EXPORT", "-I.", "-Iplatform/desktop/macos"]
    for kind in MOVIES:
        source = work / f"{kind}.c"
        sources = [source, "runtime/movie.c"]
        options = []
        if kind in ("attract", "ending"):
            source.write_text(movies.ATTRACT_DRIVER if kind == "attract" else movies.ENDING_DRIVER)
            sources.extend(["platform/n64/tools/frame_metadata.c", f"runtime/{kind}.c"])
            if kind == "attract":
                options.append("-DKI_CACHE_ATTRACT")
            else:
                sources.extend(["runtime/selection.c", "runtime/selection_art.c"])
        else:
            source.write_text(movies.DRIVER)
            if kind != "versus":
                options.append("-DKI_CACHE_VICTORY=1")
            if kind == "eyedol-victory":
                options.append("-DKI_CACHE_EYEDOL=1")
        subprocess.run(
            [cc, "-std=c11", *flags, *options, *sources, "-o", folder / f"decode-{kind}"],
            check=True,
        )

    # Assertions retain __FILE__. Keep the disposable checkout out of the binary.
    source = Path(os.path.relpath(work / "fall.c", ROOT))
    source.write_text(falls.DRIVER)
    # MinGW GCC does not ship the ASan/UBSan runtimes.
    checks = (
        ["-ftrapv"]
        if os.name == "nt"
        else ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    )
    subprocess.run(
        [
            cc,
            "-std=gnu11",
            *flags,
            "-fno-fast-math",
            "-ffp-contract=off",
            "-frounding-math",
            *checks,
            source,
            "runtime/fall_scene.c",
            "runtime/movie.c",
            "-lm",
            "-o",
            folder / "export-fall",
        ],
        check=True,
    )
    shared = (
        ["-dynamiclib", "-install_name", f"@rpath/{LIBRARY}"]
        if sys.platform == "darwin"
        else ["-shared", "-fPIC"]
    )
    subprocess.run(
        [cc, "-O2", *shared, sdk_common() / "lz4_compress.c", "-o", folder / LIBRARY],
        check=True,
    )
    subprocess.run(
        [
            cxx,
            "-O2",
            "-std=c++17",
            "-Ithird_party/dcs",
            "tools/assets/render_dcs_cue.cpp",
            "third_party/dcs/DCSDecoder.cpp",
            "third_party/dcs/DCSDecoderNative.cpp",
            "-o",
            folder / "render_dcs_cue",
        ],
        check=True,
    )
    program = assets.build_dcs_streams(work / "dcs")
    if os.name == "nt":
        program = program.with_suffix(".exe")
    program.replace(folder / program.name)
    return subprocess.check_output([cc, "--version"], text=True)


def revision():
    snapshot = ROOT / ".ki-native.zip"
    if not (ROOT / ".git").exists() and snapshot.is_file():
        return digest(snapshot)
    return subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()


def export_source(work, commit):
    snapshot = ROOT / ".ki-native.zip"
    if not (ROOT / ".git").exists() and snapshot.is_file():
        if digest(snapshot) != commit:
            raise ValueError("Native game source changed during the build.")
        with zipfile.ZipFile(snapshot) as archive:
            archive.extractall(work)
        return
    archive = work / "source.tar"
    subprocess.run(["git", "archive", "-o", archive, commit], cwd=ROOT, check=True)
    if os.name == "nt":
        # Windows normally needs extra privileges to recreate Git symlinks.
        with tarfile.open(archive) as source:
            source.extractall(
                work, members=(m for m in source if m.isfile() or m.isdir()), filter="data"
            )
            for member in source.getmembers():
                if member.issym():
                    link = tarfile.data_filter(member, work)
                    dest = work / link.name
                    shutil.copyfile(dest.parent / link.linkname, dest)
    else:
        subprocess.run(["tar", "-xf", archive], cwd=work, check=True)
    archive.unlink()


def prepare(destination=None, *, sdk=None, work_parent=None):
    commit = revision()
    build = work_parent or ROOT / "build"
    build.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=build) as temp:
        work = Path(temp)
        tree = work / "source"
        tree.mkdir()
        export_source(tree, commit)
        folder = work / "helpers"
        folder.mkdir()
        subprocess.run(
            [sys.executable, "tools/ki-builder/native_helpers.py", "--compile", folder],
            cwd=tree,
            env=dict(host_environment(), N64_SDK_ROOT=sdk.as_posix()) if sdk else None,
            check=True,
        )
        manifest = identities(folder, commit, sdk)
        manifest["compiler"] = (work / "compiler.txt").read_text()
        (folder / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
        verify(folder, commit, sdk)
        destination = destination or build / "native-helpers"
        destination.mkdir(exist_ok=True)
        for name in (*PROGRAMS, LIBRARY, "manifest.json"):
            if sdk:
                # A managed cache may live on a different volume.
                shutil.copy2(folder / name, destination / name)
            else:
                (folder / name).replace(destination / name)
        print(f"Prepared {len(PROGRAMS)} host programs and {LIBRARY} for {commit[:12]}")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--compile":
        target = Path(sys.argv[2])
        (target.parent / "compiler.txt").write_text(compile_programs(target, target.parent))
    elif len(sys.argv) == 1:
        prepare()
    else:
        sys.exit("Usage: python3 tools/ki-builder/native_helpers.py")
