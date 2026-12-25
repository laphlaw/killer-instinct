#!/usr/bin/env python3
"""Fit a dark frame of the arcade Ultra 64 movie to Chicago Rooftop's left screen."""

import argparse
from pathlib import Path
import subprocess

import numpy as np

from logo_frames import read_scene


def screen_rows(frame, width, height):
    scaled_width = round(height * 320 / 240)
    command = [
        "ffmpeg",
        "-hide_banner",
        "-loglevel",
        "error",
        "-f",
        "rawvideo",
        "-pixel_format",
        "rgb24",
        "-video_size",
        "320x240",
        "-i",
        "pipe:0",
        "-vf",
        f"scale={scaled_width}:{height}:flags=area,pad={width}:{height}:{(width - scaled_width) // 2}:0",
        "-frames:v",
        "1",
        "-threads",
        "1",
        "-f",
        "rawvideo",
        "-pix_fmt",
        "rgb24",
        "pipe:1",
    ]
    film = subprocess.run(command, input=frame.tobytes(), capture_output=True, check=True).stdout
    rgb = np.frombuffer(film, dtype=np.uint8).reshape(height, width, 3).astype(np.uint16) >> 3
    bgr555 = rgb[:, :, 0] | (rgb[:, :, 1] << 5) | (rgb[:, :, 2] << 10)
    return bgr555


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--frames", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    # The red Nintendo sign has settled and the emblem is between flashes.
    frame = read_scene(args.frames, 4)[68]
    width, height = 50, 34
    colors, indices = np.unique(screen_rows(frame, width, height), return_inverse=True)
    if colors.size > 256:
        raise ValueError("Chicago Rooftop still needs more than 256 colors")

    with args.output.open("w") as header:
        header.write("/* Generated from arcade attract scene 83, frame index 68. */\n")
        header.write("static const uint16_t chicago_rooftop_ultra64_palette[] = {\n")
        for start in range(0, colors.size, 8):
            header.write(
                "    " + ", ".join(f"0x{color:04x}" for color in colors[start : start + 8]) + ",\n"
            )
        header.write("};\n")
        header.write(
            f"static const uint8_t chicago_rooftop_ultra64_still[{height}][{width}] = {{\n"
        )
        for row in indices.reshape(height, width):
            header.write("    {" + ", ".join(f"0x{index:02x}" for index in row) + "},\n")
        header.write("};\n")


if __name__ == "__main__":
    main()
