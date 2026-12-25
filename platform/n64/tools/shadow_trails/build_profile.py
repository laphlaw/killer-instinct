"""Turn the host renderer's per-tick pixel errors into exact pose-sequence matches."""

import argparse
from collections import defaultdict
from pathlib import Path
import subprocess


def select(lines):
    totals = {}
    keep_tail = set()
    for line in lines:
        poses, errors = line.split("|")
        draw_cost, retain_last, *poses = map(int, poses.split())
        key = tuple(poses)
        if retain_last:
            keep_tail.add(key)
        costs = list(map(int, errors.split()))
        front = 1 << (len(poses) - 1)
        assert len(costs) == front and costs[-1] == 0
        scores = totals.setdefault(key, [0] * front)
        for i, error in enumerate(costs):
            scores[i] += error + draw_cost * (front + i).bit_count()
    selected = {}
    for key, scores in totals.items():
        front = len(scores)

        # Prefer fewer changed pixels, then the earlier draw order on a tie.
        def rank(i):
            mask = front + i
            return scores[i], -mask.bit_count(), tuple(j for j in range(len(key)) if mask >> j & 1)

        # The oldest pose occupies bit zero. Keep both ends of long trails
        # and avoid gaps wider than one pose between the retained images.
        choices = range(front)
        if key in keep_tail:
            choices = [i for i in range(1, front, 2) if (i | (i << 1)) & (front - 1) == front - 1]
        keep = front + min(choices, key=rank)
        if keep != 2 * front - 1:
            selected[key] = keep
    return selected


def header(selected):
    # Group by front pose. Each record starts with the keep mask, whose
    # highest set bit gives the length, followed by the remaining pose IDs.
    keys = sorted({pose for poses in selected for pose in poses})
    if len(keys) > 256:
        raise ValueError("shadow profile exceeds the byte-sized pose index")
    indices = {key: index for index, key in enumerate(keys)}
    groups = defaultdict(list)
    for poses, keep in sorted(selected.items()):
        assert keep.bit_length() == len(poses)
        group = groups[poses[-1]]
        group.append(keep)
        group.extend(indices[pose] for pose in reversed(poses[:-1]))

    # The upper 20 bits hold the exact pose key. The low 12 bits locate
    # its records. A final offset terminates the last group.
    offsets, records = [], []
    for key in keys:
        offsets.append((key << 12) | len(records))
        records.extend(groups[key])
    if len(records) >= 4096:
        raise ValueError("shadow profile exceeds the 12-bit record offset")
    offsets.append(len(records))
    return (
        "/* Generated from local fight replays. */\n"
        "static const uint32_t shadow_index[] = {" + ", ".join(map(str, offsets)) + "};\n"
        "static const uint8_t shadow_records[] = {" + ", ".join(map(str, records)) + "};\n"
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("profile", nargs="+")
    args = parser.parse_args()
    scores = subprocess.run(args.profile, check=True, capture_output=True, text=True).stdout
    selected = select(scores.splitlines())
    if not selected:
        raise ValueError("the replays produced no calibrated shadow trails")
    args.output.write_text(header(selected))


if __name__ == "__main__":
    main()
