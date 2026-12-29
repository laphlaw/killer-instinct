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
