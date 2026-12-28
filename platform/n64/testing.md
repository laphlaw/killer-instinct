# N64 emulator testing

[N64 overview](README.md)

## Test in Ares

Use the same QA app for manual play and automated gameplay tests. Open
the ROM normally to play. The test runner supplies command-line options
for scripted controller input and headless operation. For host-side unit
tests, run `gmake test-unit-n64`.

The QA build starts N64 scanout at the beginning of active video, after
the game selects its display buffer. It also waits for Vulkan to finish
reading that buffer before resuming emulation. Both fixes help prevent
flickering or missing HUD rows.

### Set up automated tests on macOS

If you already have a compatible QA build, set `ARES_QA` to its executable
and proceed to the test command below. Otherwise build one from upstream
[Ares](https://github.com/ares-emulator/ares) with Xcode and CMake 3.28 or
newer. From the KI checkout, run:

```sh
python3 platform/n64/tools/build_ares_qa.py
```

The tests use `build/tools/ares-ki-qa.app` when `ARES_QA` is not set.

The builder fetches the Ares commit pinned in
[upstream.json](tools/ares/upstream.json) into `build/tools/ares-upstream/`
and applies the QA patches listed there. To use an existing Ares checkout
at that commit, pass `--source /path/to/ares`. The builder restores its
source files afterward.

Reuse that executable across KI builds and worktrees. Rebuild it when the pin
or a patch changes. You can also save its absolute path as `ARES_QA` in your
[local config](../../BUILD.md#local-machine-settings). If you move the app,
keep its sibling `.build.json` receipt next to it with the same base name.
The test runner warns if it cannot verify the executable and patches.

### Gameplay checks

Choose a [focused check](../../CONTRIBUTING.md#choose-the-tests) for the
affected behavior. For changes spanning multiple flows, the end-to-end
command builds the ROM, tests controls, arcade ladder and practice mode,
and prints the path to an `acceptance.json` receipt under `build/verification/`.

```sh
python3 tools/local_config.py -- gmake verify-n64-e2e
```

The end-to-end command also runs the ending regression on a separate diagnostic
ROM. To run just that check, use the following command.

```sh
python3 tools/local_config.py -- gmake -j8 verify-n64-ending
```

The test starts Jago at the last arcade bout with Eyedol one hit from defeat.
It supplies neutral CPU input and a light punch, then checks the knockout,
the three boss scenes and Jago’s three ending scenes in order. Once credits
are on screen, Ares presses A and verifies that the title screen stays up.
The check uses a fresh save and writes its own receipt under `build/verification/`.

To play all ten Practice Combo Challenge recordings against the exact game ROM:

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/check_combo_challenges.py \
  --rom build/n64-game/Killer-Instinct.z64 --output build/verification/combo-challenges
```

The values the game boots with are locked in
[startup_values.json](tests/startup_values.json). Unit tests check the source
against it. To read them from a running game in every arena, use
`python3 tools/local_config.py -- gmake verify-n64-startup`.

To check for stalls during the 2025 intro, use a new output directory.
The first three cold boots play the narration through the next logo.
The fourth presses Start during the narration and checks for the title screen.
Each boot uses a separate save directory.

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/check_opening.py \
  --rom build/n64-game/Killer-Instinct.z64 --out build/verification/opening
```

## Check speed and size

Run the performance sweep for a specific timing risk during gameplay.
Skip it for menu presentation, documentation or diagnostic text alone.

```sh
python3 tools/local_config.py -- gmake -j4 verify-n64-perf
```

`verify-n64-perf` measures seeded fights on every arena, plus
[scenes](tests/performance/scenes.json) for roof falls, lightning, Ultras,
finishers, heavy blood, Eyedol and arena loads. It compares them with
[ares-baseline.json](tests/performance/ares-baseline.json). Set
`N64_PERF_PARENT` to the `results.json` of a run on the parent commit to check
against that as well. Any gameplay difference fails. Moving code without changing
it moves timing too, so each measurement is an average of four link layouts, and
[the limits](tools/fight_performance_limits.py) are above what layout alone does.

For individual matchups, use the [fight replays](replays.md).

### ROM size and boot memory

Check size when ROM space or boot heap is at risk, or for a distribution build.

```sh
python3 tools/local_config.py -- gmake -j4 verify-n64-size
```

`verify-n64-size` reports the ROM, the program and the heap left at boot in Ares,
and warns about any growth since
[size-baseline.json](tests/performance/size-baseline.json). It fails only when
the ROM no longer fits below the SummerCart menu, or when the heap left at boot
is under 28 KiB. The largest stages take about 20 KiB of that heap when they
load, and the fight needs the rest.

`N64_PERF_ACCEPT` allows a slower result for the written reason it holds.
`N64_SIZE_ACCEPT` allows a boot heap below the floor in the same way; nothing
allows a ROM past the SummerCart menu. `N64_PERF_RECORD` and `N64_SIZE_RECORD` record a new baseline
with its reason. Ares results say nothing about console timing.

## Check frames

```sh
python3 tools/local_config.py -- gmake -j4 verify-n64-frames
```

`verify-n64-frames` plays seeded fights on every arena and the [performance scenes](tests/performance/scenes.json), draws
each simulation tick once, and compares a hash of every presented frame with
[ares-baseline.json](tests/frames/ares-baseline.json). Run it for a renderer change
that should not change the picture. It takes about four minutes. A difference
fails, names the arena and ticks, and saves some of the frames as PNGs. To get the
matching picture from another checkout, run it there with
`N64_FRAMES_ARGS='--dump "Castle: fight" 120'`. `N64_FRAMES_RECORD` records a new
baseline with its reason. The FPS counter is off, because it
shows measured time. Menus, movies, Ready, results and frame pacing are not covered.

## Additional checks

- [Ultra 64 logo preview](media.md#preview-ultra-64)
- [Leaderboard saves](diagnostics.md#verify-leaderboard-saves)
- [Physical console tests](hardware.md)
