"""Find Mac prerequisites even when Builder is opened from Finder."""

import os
import platform
import shutil
import subprocess
import sys
from pathlib import Path


def prefix():
    return Path("/opt/homebrew" if platform.machine() == "arm64" else "/usr/local")


def search_path():
    home = prefix()
    return os.pathsep.join(
        map(
            str,
            (
                Path(sys.executable).parent,
                home / "opt/texinfo/bin",
                home / "bin",
                Path("/usr/local/bin"),
                os.environ.get("PATH", "/usr/bin:/bin"),
            ),
        )
    )


def install_command():
    home = prefix()
    required = {
        "pkgconf": "bin/pkg-config",
        "make": "bin/gmake",
        "gnu-sed": "bin/gsed",
        "texinfo": "opt/texinfo/bin/makeinfo",
        "lz4": "opt/lz4/lib/liblz4.dylib",
        "zstd": "opt/zstd/lib/libzstd.dylib",
        "rom-tools": "bin/chdman",
    }
    packages = [name for name, path in required.items() if not (home / path).is_file()]
    if not packages:
        return []
    brew = shutil.which("brew", path=search_path())
    if not brew:
        raise ValueError(
            "Install Apple Command Line Tools and Homebrew (https://brew.sh), then retry. You can also choose Docker."
        )
    return [brew, "install", *packages]


def interactive_setup():
    """Offer Homebrew installation only in an interactive, online native build."""
    if not sys.stdin or not sys.stdin.isatty():
        return
    command = install_command()
    if command:
        print("Suggested Mac tools:", " ".join(command))
        if input("Install these packages with Homebrew? [y/N] ").lower() in ("y", "yes"):
            subprocess.run(command, check=True)


if __name__ == "__main__":
    # bootstrap.sh runs this with isolated Python and a clean search path.
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    os.environ["PATH"] = search_path()
    os.environ["PYTHONNOUSERSITE"] = "1"
    from native_build import main

    print(f"Using private Python {platform.python_version()}", flush=True)
    main(bootstrap_seconds=int(sys.argv.pop(1)))
