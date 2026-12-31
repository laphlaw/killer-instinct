"""Connect terminal requests to the same jobs and release policy as the window."""

import subprocess
import threading
from contextlib import closing, nullcontext
from pathlib import Path

import asset_folder
import builder_source
import game_releases
from builder import ROOT, TARGETS, Build, docker_path
from docker_setup import external_env


def run(args, choose_voices):
    if args.toolchain or args.ares:
        raise ValueError("Use the native checkout CLI for --toolchain or --ares.")
    if args.method == "docker":
        if args.offline or args.setup:
            raise ValueError("--offline and --setup are available for native builds only.")
        docker = docker_path()
        if not docker:
            raise ValueError(
                "Docker was not found. Install Docker with Compose or use --method native."
            )
        if args.check:
            try:
                subprocess.run(
                    [docker, "compose", "version"], check=True, env=external_env(), timeout=20
                )
            except subprocess.SubprocessError as exc:
                raise ValueError(
                    "Docker Compose is unavailable. Install Compose or use --method native."
                ) from exc
            print("Docker Compose found")
            return None

    release = None
    if builder_source.FROZEN:
        if args.offline and not args.pinned:
            release = game_releases.cached(ROOT / "cache")
            if not release:
                raise ValueError("No cached stable game. Build online first.")
        else:
            release, note = game_releases.select(ROOT, builder_source.RELEASE, pinned=args.pinned)
            if note:
                print(note)
        print(f"Building game v{release['version']} with {args.method}", flush=True)

    result = []

    def send(kind, value):
        if kind == "log":
            if not value.startswith(("Ready:", "SHA-256:", "Build time:")):
                print(value, end="", flush=True)
        elif kind == "status":
            print(value, flush=True)
        elif kind in ("ready", "error", "cancelled"):
            result.append((kind, value))

    target = next(name for name, (service, _) in TARGETS.items() if service == args.target)
    inputs = (
        closing(asset_folder.Selection(args.assets.resolve())) if args.assets else nullcontext()
    )
    with inputs as selection:
        job = Build(
            target,
            selection.arcade if selection else (),
            send,
            method=args.method,
            output=args.output.resolve(),
            cache=args.cache,
            voices=choose_voices(selection.voices, args.voices) if selection else {},
            narration_2025=args.year == "2025",
            include_menu=args.include_menu,
            release=release,
            offline=args.offline,
            action="--setup" if args.setup else "--check" if args.check else None,
        )
        worker = threading.Thread(target=job.run)
        worker.start()
        try:
            # A timed wait remains interruptible on Windows.
            while worker.is_alive():
                worker.join(0.2)
        except KeyboardInterrupt:
            job.cancel.set()
            worker.join()
            raise SystemExit(130) from None
    if not result:
        raise RuntimeError("Build worker stopped unexpectedly.")
    kind, value = result[-1]
    if kind != "ready":
        raise RuntimeError(value)
    return Path(value) if args.assets else None


if __name__ == "__main__":
    from native_build import main

    main(managed=True)
