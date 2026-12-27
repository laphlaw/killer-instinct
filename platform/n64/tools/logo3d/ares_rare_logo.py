#!/usr/bin/env python3
"""Run the Rareware badge test ROMs in Ares and compare them with the source.

  capture  --rom rare-logo-capture.z64 --frames attract-frames.bin --out DIR
           Screenshots every picture (the ROM holds each one), then writes
           DIR/compare.png (source left, Ares right, chosen pictures),
           DIR/ares.mp4 (Ares pictures at the opening's rate, two 58.98 Hz
           ticks each) and DIR/side-by-side.mp4 (source | Ares).
  timing   --rom rare-logo-test.z64 [--loops 2]
           Plays the real-time ROM and reports the draw time per picture.

Ares only; no hardware access. ARES_QA names the patched Ares.
"""

import argparse
import os
import subprocess
import sys
import time
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
from ares import Ares  # noqa: E402
from logo_frames import read_scene  # noqa: E402

SCENE, PICTURES = 1, 126
RATE = 58.981182643489 / 2
COMPARE = (0, 6, 12, 18, 24, 36, 48, 60, 72, 85, 97, 104, 113, 120)


def ares_executable():
    exe = os.environ.get("ARES_QA")
    if not exe:
        raise SystemExit("Set ARES_QA to the patched Ares (see platform/n64/testing.md)")
    return exe


def capture(a):
    a.out.mkdir(parents=True, exist_ok=True)
    source = read_scene(a.frames, SCENE)
    wanted = sorted(int(x) for x in a.pictures.split(",")) if a.pictures else range(PICTURES)
    q = Ares(str(a.rom.resolve()), "rare-capture", executable=ares_executable())
    try:
        q.wait("RARE_BOOT ", timeout=60)
        for n in wanted:
            q.wait("RARE_SHOW ", lambda r: r["picture"] == n, timeout=120)
            path = a.out / f"ares-{n:03d}.png"
            path.unlink(missing_ok=True)
            q.command(f"screenshot {path}")
            deadline = time.monotonic() + 15
            while not (path.is_file() and path.stat().st_size > 500):
                if time.monotonic() > deadline:
                    raise TimeoutError(str(path))
                time.sleep(0.025)
            time.sleep(0.05)
            if n % 20 == 0:
                print("captured", n, flush=True)
    finally:
        q.close()
    if a.pictures:
        return
    shots = [
        Image.open(a.out / f"ares-{n:03d}.png").convert("RGB").resize((320, 240))
        for n in range(PICTURES)
    ]
    sheet = Image.new("RGB", (640, len(COMPARE) * 254), (40, 40, 40))
    d = ImageDraw.Draw(sheet)
    for r, n in enumerate(COMPARE):
        sheet.paste(Image.fromarray(source[n]), (0, r * 254 + 14))
        sheet.paste(shots[n], (320, r * 254 + 14))
        d.text((4, r * 254 + 1), f"arcade scene 77, picture {n}", fill=(255, 255, 0))
        d.text((324, r * 254 + 1), f"N64 in Ares, picture {n}", fill=(0, 255, 255))
    sheet.save(a.out / "compare.png")
    side = a.out / "side"
    side.mkdir(exist_ok=True)
    for n in range(PICTURES):
        im = Image.new("RGB", (1280, 520), (0, 0, 0))
        im.paste(Image.fromarray(source[n]).resize((640, 480), Image.LANCZOS), (0, 40))
        im.paste(shots[n].resize((640, 480), Image.LANCZOS), (640, 40))
        d = ImageDraw.Draw(im)
        d.text((8, 12), "Arcade FMV, scene 77", fill=(220, 220, 220))
        d.text((648, 12), "N64 real-time (Tiny3D), captured in Ares", fill=(220, 220, 220))
        d.text((1180, 12), f"{n:3d}/{PICTURES - 1}", fill=(160, 160, 160))
        im.save(side / f"{n:03d}.png")
    enc = ["-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "14", "-preset", "slow"]
    subprocess.run(
        [
            "ffmpeg",
            "-y",
            "-loglevel",
            "error",
            "-framerate",
            f"{RATE:.6f}",
            "-i",
            str(a.out / "ares-%03d.png"),
            "-vf",
            "scale=640:480:flags=lanczos",
            *enc,
            str(a.out / "ares.mp4"),
        ],
        check=True,
    )
    subprocess.run(
        [
            "ffmpeg",
            "-y",
            "-loglevel",
            "error",
            "-framerate",
            f"{RATE:.6f}",
            "-i",
            str(side / "%03d.png"),
            *enc,
            str(a.out / "side-by-side.mp4"),
        ],
        check=True,
    )
    print(a.out / "compare.png")
    print(a.out / "ares.mp4")
    print(a.out / "side-by-side.mp4")


def timing(a):
    q = Ares(str(a.rom.resolve()), "rare-timing", executable=ares_executable())
    times = {}
    try:
        q.wait("RARE_BOOT ", timeout=60)
        for _ in range(a.loops):
            state = q.wait("RARE_LOOP ", timeout=120)
            print("loop", int(state["n"]), "peak draw", int(state["peak_us"]), "us", flush=True)
        for line in q.lines:
            if line.startswith("RARE picture="):
                parts = dict(kv.split("=") for kv in line.split()[1:])
                times.setdefault(int(parts["picture"]), []).append(int(parts["draw_us"]))
    finally:
        q.close()
    # The first draw of a loop includes the one-off setup; report it apart.
    first = times.get(0, [0])
    steady = [t for n, ts in times.items() for t in (ts[1:] if n == 0 else ts)]
    budget = 2e6 / 58.981182643489
    print(
        f"first picture {first} us (setup); pictures {len(times)}; "
        f"draw mean {np.mean(steady):.0f} us, max {max(steady)} us; budget {budget:.0f} us per picture"
    )


def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("capture")
    c.add_argument("--rom", type=Path, required=True)
    c.add_argument("--frames", type=Path, required=True)
    c.add_argument("--out", type=Path, required=True)
    c.add_argument("--pictures", help="only these pictures, comma-separated; no sheet or video")
    c.set_defaults(fn=capture)
    t = sub.add_parser("timing")
    t.add_argument("--rom", type=Path, required=True)
    t.add_argument("--loops", type=int, default=2)
    t.set_defaults(fn=timing)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
