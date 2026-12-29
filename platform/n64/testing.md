# N64 emulator testing

[N64 overview](README.md)

## Test in Ares

One Ares QA build handles both manual play and scripted tests (includes active-video scanout sync and Vulkan read-wait fixes for HUD stability). For host-side N64 unit tests, run `gmake test-unit-n64`.

### Build Ares QA (macOS)

Skip if `ARES_QA` is already set. Needs Xcode and CMake 3.28+:

```sh
python3 platform/n64/tools/build_ares_qa.py
```

- Outputs `build/tools/ares-ki-qa.app` (used when `ARES_QA` is unset).
- Fetches the commit and QA patches pinned in [upstream.json](tools/ares/upstream.json) into `build/tools/ares-upstream/` (or pass `--source /path/to/ares`; restores source files afterward).
- Reuse across worktrees; save its path as `ARES_QA` in [local.toml](../../BUILD.md#local-machine-settings) and keep its sibling `.build.json` receipt beside it. Rebuild when the pin or patches change.

### Gameplay checks

Full E2E (builds ROM, tests controls, arcade ladder, Practice, and ending regression; writes `acceptance.json` under `build/verification/`):

```sh
python3 tools/local_config.py -- gmake verify-n64-e2e
```

Ending regression only (Jago KO on Eyedol → 3 boss scenes → 3 Jago ending scenes → credits skip → title screen, fresh save):

```sh
python3 tools/local_config.py -- gmake -j8 verify-n64-ending
```

All 10 Practice Combo Challenges against the game ROM:

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/check_combo_challenges.py \
  --rom build/n64-game/Killer-Instinct.z64 --output build/verification/combo-challenges
```

Verify [locked boot values](tests/startup_values.json) in every arena:

```sh
python3 tools/local_config.py -- gmake verify-n64-startup
```

2025 intro stall check (3 cold boots through next logo + 1 boot pressing Start during narration → title screen; fresh `--out` dir):

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/check_opening.py \
  --rom build/n64-game/Killer-Instinct.z64 --out build/verification/opening
```

## Check speed and size

Run for gameplay timing risks (skip for menu/docs/diagnostic-text-only changes):

```sh
python3 tools/local_config.py -- gmake -j4 verify-n64-perf
```

- Runs seeded fights on all arenas + [scenes.json](tests/performance/scenes.json) (roof falls, lightning, Ultras, finishers, heavy blood, Eyedol, arena loads) across 4 link layouts against [ares-baseline.json](tests/performance/ares-baseline.json) ([limits](tools/fight_performance_limits.py)). Any gameplay diff fails.
- Also compare against parent commit with `N64_PERF_PARENT=/path/to/parent/results.json`.
- For single matchups, see [replays.md](replays.md).

### ROM size and boot memory

Run when ROM space or boot heap is at risk, or for distribution builds:

```sh
python3 tools/local_config.py -- gmake -j4 verify-n64-size
```

- Compares against [size-baseline.json](tests/performance/size-baseline.json) (warns on growth).
- Fails if ROM exceeds the SummerCart menu ceiling or boot heap drops below 28 KiB (largest stages need ~20 KiB on load).
- Override env vars (with reason): `N64_PERF_ACCEPT`, `N64_SIZE_ACCEPT` (never overrides SummerCart ceiling), `N64_PERF_RECORD`, `N64_SIZE_RECORD`.
- Ares timing ≠ console timing.

## Check frames

Run for rendering refactors expected to preserve pixels (~4 min):

```sh
python3 tools/local_config.py -- gmake -j4 verify-n64-frames
```

- Hashes every presented frame across all arenas and [scenes.json](tests/performance/scenes.json) against [ares-baseline.json](tests/frames/ares-baseline.json) (FPS counter off; excludes menus, movies, Ready, results, pacing).
- On failure, names arena/ticks and dumps PNGs. Dump matching frames from another checkout: `N64_FRAMES_ARGS='--dump "Castle: fight" 120'`.
- Update baseline with reason: `N64_FRAMES_RECORD`.

## More checks

- [Ultra 64 logo preview](media.md#preview-ultra-64)
- [Leaderboard saves](diagnostics.md#verify-leaderboard-saves)
- [Hardware testing](hardware.md)
