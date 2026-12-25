"""Extract the title logo mask for the warped selection backdrop."""

from pathlib import Path
import struct
from collections import deque

import numpy as np

SCREEN_W, SCREEN_H = 320, 240


def logo_runs(title, backdrop):
    title = np.frombuffer(title, dtype=np.uint8, offset=20).reshape(-1, 3).astype(np.int32)
    pixels = np.repeat(title[:, 1] * 256 + title[:, 2], title[:, 0] + 1).reshape(SCREEN_H, SCREEN_W)
    clouds = np.frombuffer(backdrop, dtype="<u2", count=SCREEN_W * SCREEN_H, offset=72).reshape(
        SCREEN_H, SCREEN_W
    )
    difference = np.maximum.reduce(
        [np.abs((pixels >> shift & 31) - (clouds >> shift & 31)) for shift in (0, 5, 10)]
    )
    y, x = np.ogrid[:SCREEN_H, :SCREEN_W]
    visible = (difference >= 3) & (14 <= x) & (x < 312) & (27 <= y) & (y < 199)
    # The shadow on the right-hand pillar is close to the old backdrop.
    visible |= (182 <= x) & (x <= 228) & (y >= 35 + (x - 182) * 24 // 46) & (y < 74)
    # Close one-pixel gaps around the original edges.
    padded = np.pad(visible, 1)
    wide = np.logical_or.reduce(
        [padded[dy : dy + SCREEN_H, dx : dx + SCREEN_W] for dy in range(3) for dx in range(3)]
    )
    padded = np.pad(wide, 1)
    matte = np.logical_and.reduce(
        [padded[dy : dy + SCREEN_H, dx : dx + SCREEN_W] for dy in range(3) for dx in range(3)]
    )
    # Close enclosed gaps in the large red emblem. The chrome wordmark
    # has intentional openings on the far left and right.
    seen = matte.copy()
    for y, x in zip(*np.where(~matte)):
        if seen[y, x]:
            continue
        seen[y, x] = True
        queue = deque([(y, x)])
        area = []
        exterior = False
        while queue:
            r, c = queue.popleft()
            area.append((r, c))
            exterior |= r in (0, 239) or c in (0, 319)
            for nr, nc in ((r - 1, c), (r + 1, c), (r, c - 1), (r, c + 1)):
                if 0 <= nr < 240 and 0 <= nc < 320 and not seen[nr, nc]:
                    seen[nr, nc] = True
                    queue.append((nr, nc))
        if exterior:
            continue
        rows, cols = np.array(area).T
        on_emblem = ((70 <= cols) & (cols <= 122)) | ((163 <= cols) & (cols <= 239))
        if on_emblem.all():
            matte[rows, cols] = True
    matte = matte.ravel()
    bounds = np.r_[0, np.flatnonzero(matte[:-1] != matte[1:]) + 1, len(matte)]
    output = bytearray()
    for start, end in zip(bounds[:-1], bounds[1:]):
        remaining = end - start
        while remaining:
            run = min(remaining, 128)
            output.append((128 if matte[start] else 0) | (run - 1))
            remaining -= run
    return output


def pack_title_storm(filesystem: Path, title):
    backdrop = (filesystem / "selection-art.bin").read_bytes()
    matte = logo_runs(title, backdrop)
    assert len(matte) <= 4096
    (filesystem / "title-storm.bin").write_bytes(struct.pack(">4sI", b"KIT3", len(matte)) + matte)
    print(f"Title logo matte: {len(matte)} bytes")
