# N64 No Mercy frame-rate baseline

December 12, 2026. Castle Interior in Ares QA with the 8 MiB Expansion Pak,
fresh save settings, normal game pacing and fight audio enabled. The diagnostic
used the current N64 game objects and cartridge assets with a session hook for
seeded pad playback and video-interface capture.

**23 No Mercy cases and 3 Ultimate combo routes reached the result handoff.**
Across the 23 No Mercy cases, median FPS was **26.45**, the range was
**12.82–39.88**, and four cases averaged below 20 FPS. Chief Thunder's Axe
Uppercut held a single frame for 21 refreshes, about **351 ms**.

## No Mercies

| Fighter | Finisher | Action ID | Displayed FPS | Longest hold (refreshes) |
| --- | --- | ---: | ---: | ---: |
| TJ Combo | Chiropractor | 76 | 26.45 | 5 |
| TJ Combo | Screen Punch | 81 | 29.01 | 4 |
| Fulgore | Eye Laser | 87 | 15.46 | 11 |
| Fulgore | Gun 'em Down | 98 | 26.32 | 4 |
| Sabrewulf | Claw Stab | 71 | 25.12 | 5 |
| Sabrewulf | Screen Punch | 83 | 20.83 | 10 |
| Jago | Sword Stab | 92 | 22.82 | 15 |
| Jago | Falling Car | 112 | 27.15 | 8 |
| Orchid | Frog Stomp | 81 | 27.63 | 8 |
| Orchid | Heart Attack | 84 | 31.42 | 4 |
| Orchid | Frog transformation | 97 | 31.72 | 9 |
| Chief Thunder | Rain Dance | 96 | 23.27 | 13 |
| Chief Thunder | Axe Uppercut | 99 | 12.98 | 21 |
| Glacius | Blob Engulf | 79 | 29.58 | 4 |
| Glacius | Ice Pick | 81 | 12.82 | 10 |
| Glacius | Acid Puddle | 92 | 28.22 | 5 |
| Cinder | Meltdown | 76 | 39.88 | 7 |
| Cinder | Lava Pool | 79 | 20.49 | 14 |
| Riptor | Deadly Venom | 82 | 18.67 | 8 |
| Riptor | Tail Stab | 85 | 26.47 | 13 |
| Riptor | Eat Opponent | 92 | 33.24 | 3 |
| Spinal | Skeleton Grab | 94 | 24.17 | 9 |
| Spinal | Shield Stab | 97 | 27.84 | 5 |

## Finishers triggered during combos

These routes replay the Ultimate inputs and reach the same cinematic action
with a live combo count of 3, 5 and 5, respectively. The FPS window ends at
result handoff, before the post-finisher Ultimate announcement.

| Fighter | Route | Action ID | Displayed FPS | Longest hold (refreshes) |
| --- | --- | ---: | ---: | ---: |
| Jago | Sword Stab in combo | 92 | 23.25 | 15 |
| Sabrewulf | Claw Stab in combo | 71 | 25.12 | 5 |
| Orchid | Heart Attack in combo | 84 | 31.42 | 4 |

## Measurement

The [replay inputs](no-mercy-scenes.json) fix the arena, opponent, starting
position, health and pad sequence for each case. The action IDs identify the
attacker's script. Orchid's Frog Stomp window starts at the frog transformation
on tick 4, which shares its setup and opening inputs with action 97. The stomp
itself starts on tick 132.

Each VI refresh records the simulation tick tagged on the displayed
framebuffer. The sample includes displayed ticks from finisher entry up to
result handoff. Displayed FPS is the number of tag changes divided by the
elapsed emulated time between the first and last included refreshes. A repeated
tag counts toward the elapsed time and the longest hold. Every replay captured
its video fields with zero missing tags.

This is one replay per case in one arena and one diagnostic link layout.
Physical N64 scanout and other arenas are pending.

## Reproduce the capture

Build the playable ROM from the checkout under test using
[BUILD.md](../../../../BUILD.md) and set up the Ares QA executable as described
in the [N64 verification guide](../../README.md). Run from the repository root.

```sh
python3 platform/n64/tests/performance/no_mercy.py build build/no-mercy-run
python3 platform/n64/tests/performance/no_mercy.py capture build/no-mercy-run
python3 platform/n64/tests/performance/no_mercy.py summarize build/no-mercy-run > build/no-mercy-run/finisher-results.json
```

Use a fresh output path for each run. The script copies and patches the
explorer's session hooks alongside that directory, links against the playable
objects, and starts Ares QA with a fresh save directory. Use `build --parent`
for a playable build outside `build/n64-game` or `capture --ares` for a
different QA executable. The summary records the ROM, input and raw log
hashes so results can be tied to the exact run.

For a separate diagnostic run, add `--timings` to `build`. The resulting
report also gives measured frame count, cumulative and peak fighter transfer
time, transfer bytes, and cumulative actor and world times in microseconds.
Use the same instrumentation when comparing runs.

## Build and evidence

| Item | Revision or SHA-256 |
| --- | --- |
| Source commit | `bc43e9bd554a08bbf7243851514cef29f2e1b22a` |
| Playable ROM | `7a2477c8f0a48d3ca33e6275153ccbf10ab21c5790a312c31ce4fe6d386c6bdb` |
| Scanout diagnostic ROM | `4bb26e5220e307d5bde2ba421ea10136145a2607a4cb59503eabf9ef0a97efe9` |
| Ares QA executable | `1a6b95c38d81f748062870ea113955196b419d49ece700f938367f9c4b6523e4` |
| Captured replay plan's scene inputs | `8afb55bf62e4a0e98da4e4f1a3f094e9865aed7468f1d13b81bd6a4c146b661b` |
| Raw scanout log | `c13e7b3d528a7e8943d5b82cc0bcd8439411be1966d17c3a06ac5b0663050774` |

The worktree's `build/no-mercy-baseline/` directory holds the local session
hooks, capture and summary scripts, and the raw evidence in
`scanout-only/scanout.log`. The corresponding `finisher-results.json` has
rates to three decimal places, sample counts and transition ticks.
