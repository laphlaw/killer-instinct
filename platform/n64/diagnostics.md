# N64 diagnostics

[N64 overview](README.md)

## Build profiles

- Base game flags: [mk/profiles/game.mk](mk/profiles/game.mk) (component ROMs can enable individual features like `KI_EFFECT_OPTIONS`).
- Opt-in diagnostic flags: [mk/profiles/diagnostics.mk](mk/profiles/diagnostics.mk). Always use a separate `N64_GAME_OUT`:

```sh
gmake -j8 n64 N64_BOOT_DIAGNOSTICS=1 N64_GAME_OUT="$PWD/build/n64-boot"
```

| Flag | Effect |
| --- | --- |
| `N64_BOOT_DIAGNOSTICS=1` | Shows startup steps; halts on audio failure (alters startup order) |
| `N64_AUDIO_HANDOFF_TRACE=1` | Logs audio device timing across match handoffs |
| `N64_STAGE_PROFILE=1`, `N64_EFFECT_PROFILE=1` | Logs stage / effect timing |
| `N64_CART_USB_TRACE=1` | Streams logs over SummerCart USB |
| `N64_FINISHER_REPLAYS=<dir>` | Packs and replays finishers in Ares |
| `N64_AI_TRACE=1` | Logs CPU AI decisions |

Effective settings are recorded in `build-config.txt` (changes rebuild affected objects; borrowed objects must match). Component ROMs use [Makefile](Makefile) and [diagnostics.mk](diagnostics.mk).

## Add a diagnostic

- Put code in `src/diagnostics/` with a header that compiles out when disabled. Use macros so disabled arguments aren't evaluated; run wrapped game work once. Hooks that can break/continue take the jump statement as their last argument (even dead branches affect GCC layout).
- To drive the main loop without editing game sources, create a directory with `session_hooks.h` + `session_driver.h` and build with `SESSION_HOOKS=<dir>` (see [session_hooks.h](src/diagnostics/session/session_hooks.h) and [fight explorer](tests/runtime/fight-explorer/session_hooks.h)).
- For alternate implementations, swap a header dir or source file in Make (like `BOOT_POLICY`).
- `tools/audit_conditionals.py --check` (run by N64 unit tests) rejects new source `#ifdef` flags unless documented in [conditional_policy.json](tools/conditional_policy.json).

## Verify leaderboard saves

Tests the [split leaderboard format](settings.md#split-leaderboard-saves) without playing matches:

1. Build `gmake -f platform/n64/Makefile records-split-check`.
2. Boot in Ares with a blank EEPROM, press A once, wait for 5 verified saves (writes synthetic entries to all 75 ranks).
3. Restart with the same EEPROM and verify `Recovered save 5/5`.

## First Castle bout clock

Build the dedicated direct-selection control with the normal game compiler settings.

```sh
gmake -j5 n64 SESSION_HOOKS="$PWD/platform/n64/tests/runtime/bout-clock" \
    N64_GAME_OUT="$PWD/build/n64-bout-clock"
```

Use a fresh save with the default difficulty (operator 2, level 13). Run the
ROM in headless, muted Ares with Homebrew Mode and the Expansion Pak enabled.
Capture ISViewer output through `CASTLE_COST end=817`. The control stops
advancing there. Stopping when the CPU call counter reaches 738 can truncate
the last record.

The hook starts Combo against Sabrewulf in the Castle interior. It supplies
the external direct-selection phase, drives right on ticks 19 through 98 and
calls the shared bout provider on each live update. It borrows the fighter
scratch only during that update. Normal builds use their existing CPU step.

Compare the log with the matching desktop `--ai-trace` from the direct
Castle control verified against MAME. The expected desktop phase is
`KI_CASTLE_PHASE=1370af11,22a9,756be104,a,757268c0,343`.

```sh
python3 platform/n64/tests/runtime/bout-clock/compare.py "$ARES_LOG" "$DESKTOP_TRACE"
```

Before starting the bout, the hook compares every pixel of the batched HUD
against separate scalar draws for all 113 READY countdown values. It varies
the timer, overlay, and row offset. The bout then covers 80 READY updates
and 738 active decisions. The two
`CASTLE_COST` records report the heap remaining and cumulative provider and
stream-read times and trial counts within each interval. Read time is part of provider time.
These timings exclude the hook's per-tick output. Verify presentation cadence
separately because the normal loop can process many updates per presentation.

### Compare Castle presentation cadence

These two session hooks use the same direct opening and human inputs. The
baseline calls the normal CPU step. The clock hook uses the provider above.
Both retain the game's render, audio and catch-up loop. The CPU decisions can
differ between builds, so their rendering workloads can differ too.

```sh
for mode in baseline pace; do
    gmake -j5 n64 SESSION_HOOKS="$PWD/platform/n64/tests/runtime/bout-clock-$mode" \
        N64_GAME_OUT="$PWD/build/n64-bout-clock-$mode"
done
```

Run each headless and muted in Ares with the settings above through
`CASTLE_PACE tick=818`. Use the verified N64 trace from the decision check
as the third argument.

```sh
python3 platform/n64/tests/runtime/bout-clock-pace/report.py \
    "$BASELINE_LOG" "$PACE_LOG" "$ARES_LOG"
```

The first record is the first submission reaching or crossing tick 80.
The report uses the actual tick at that submission. Counters measure display
submissions, including repeated pictures, and elapsed video interrupts (VI).
CPU time includes simulation and audio. Only two counter records are emitted,
with per-update tracing and the copy and pose probes disabled. The final RNG
check detects a different clock endpoint. Keep the full decision comparison
as the separate fidelity test.
