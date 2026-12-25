#!/usr/bin/env python3
"""Exercise the packaged desktop game through the platform's window host."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import re
import shlex
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=("macos", "linux", "windows"))
    parser.add_argument("--executable", required=True, type=Path)
    parser.add_argument("--resources", type=Path, help="Prepared Linux Resources directory")
    parser.add_argument("--runner", default="", help="Optional executable prefix such as wine")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    exe = args.executable.resolve(strict=True)
    digest = hashlib.sha256(exe.read_bytes()).hexdigest()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    env = os.environ.copy()
    for name in ("KI_RESOURCES", "KI_ASSETS"):
        env.pop(name, None)
    if args.platform == "macos":
        contents = exe.parent.parent
        plist = plistlib.loads((contents / "Info.plist").read_bytes())
        assert plist["CFBundleExecutable"] == exe.name, plist["CFBundleExecutable"]
        resources = contents / "Resources"
    elif args.platform == "linux":
        if not args.resources:
            parser.error("Linux requires --resources")
        resources = args.resources.resolve()
        env["KI_RESOURCES"] = str(resources)
    else:
        resources = exe.parent
        for name in ("SDL2.dll", "SDL2-LICENSE.txt"):
            assert (resources / name).stat().st_size > 0, name
        env.setdefault("WINEDEBUG", "-all")
    for name in (
        "assets/fighter-stream.bin",
        "presentation/presets/original.json",
        "DCS-LICENSE.txt",
        "assets/fonts/BarlowSemiCondensed-SemiBold.ttf",
        "FONT-LICENSE.txt",
    ):
        assert (resources / name).stat().st_size > 0, name

    if args.platform == "linux":
        env.update(SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
    command = [
        *shlex.split(args.runner),
        str(exe),
        "--window-test",
        "--lab",
        "--mute",
        "--ticks",
        "90",
        "--no-diagnostics",
        "--records-file",
        "records.json",
        "--snapshot",
        "frame.png",
    ]
    log = output / "window.log"
    with log.open("wb") as stream:
        subprocess.run(
            command,
            cwd=output,
            env=env,
            stdout=stream,
            stderr=subprocess.STDOUT,
            check=True,
            timeout=120,
        )
    result = log.read_text(errors="replace")
    assert re.search(r"MAC_RESULT ticks=90 frames=[1-9]\d* .*errors=0,0,0", result), log
    if args.platform == "linux":
        assert "LINUX_HOST video=dummy" in result, log
    if args.platform == "windows":
        assert "WINDOWS_HOST video=" in result, log
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest, exe
    assert (output / "frame.png").read_bytes().startswith(b"\x89PNG\r\n\x1a\n")
    receipt = output / "acceptance.json"
    receipt.write_text(
        json.dumps(
            dict(
                passed=True,
                platform=args.platform,
                host_os=platform.system(),
                executable=str(exe),
                runner=args.runner,
                sha256=digest,
                resources=str(resources),
                log=str(log),
            ),
            indent=2,
        )
        + "\n"
    )
    print(receipt)


if __name__ == "__main__":
    main()
