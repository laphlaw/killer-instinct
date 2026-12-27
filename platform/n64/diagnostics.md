# N64 diagnostics

[N64 overview](README.md)

## Build profiles

[mk/profiles/game.mk](mk/profiles/game.mk) lists every definition the game
passes to its compilers, with features apart from sizes and periods. A component ROM can enable individual features such as `KI_EFFECT_OPTIONS`.
[mk/profiles/diagnostics.mk](mk/profiles/diagnostics.mk) holds opt-in settings
for the same game. Give each a separate output directory.

```sh
gmake -j8 n64 N64_BOOT_DIAGNOSTICS=1 N64_GAME_OUT="$PWD/build/n64-boot"
```

| Setting | Effect |
| --- | --- |
| `N64_BOOT_DIAGNOSTICS=1` | Shows each startup step and stops on an audio failure. Uses a different startup order. |
| `N64_AUDIO_HANDOFF_TRACE=1` | Records audio device timing across match handoffs. |
| `N64_STAGE_PROFILE=1`, `N64_EFFECT_PROFILE=1` | Log stage or effect costs. |
| `N64_CART_USB_TRACE=1` | Sends log text over SummerCart USB. |
| `N64_FINISHER_REPLAYS=<directory>` | Packs and replays finishers in an emulator. |
| `N64_AI_TRACE=1` | Logs recovered CPU decisions. |

Each build records its effective settings in `build-config.txt`. Changing a
setting rebuilds the affected objects, and a diagnostic that borrows objects
from another build must match its file. Component ROMs use
[Makefile](Makefile) and [diagnostics.mk](diagnostics.mk), and keep their own
flags.

## Add a diagnostic

- Put the code under `src/diagnostics/` and give callers a header whose
  disabled form compiles out. Use macros where arguments must not be
  evaluated, and run wrapped game work exactly once. A hook that can leave a
  loop takes the statement as its last argument, because even a dead branch
  changes how GCC lays out the function.
- To drive the main loop, add a directory with `session_hooks.h` and
  `session_driver.h`, and build with `SESSION_HOOKS=<directory>`. See
  [session_hooks.h](src/diagnostics/session/session_hooks.h) and the
  [fight explorer](tests/runtime/fight-explorer/session_hooks.h). Do not copy
  or edit game sources.
- For a different implementation, select a header directory or source file in
  the build, as `BOOT_POLICY` does.
- `tools/audit_conditionals.py --check` runs with the N64 unit tests and
  rejects a build flag in a source file unless
  [conditional_policy.json](tools/conditional_policy.json) gives a reason.

## Verify leaderboard saves

This check exercises the [split leaderboard format](settings.md#split-leaderboard-saves).

To exercise the save code without playing matches, build the component ROM
with `gmake -f platform/n64/Makefile records-split-check`. Start it in Ares
with a separate blank EEPROM, press A once and wait for five verified saves.
Restart with the same EEPROM and check for `Recovered save 5/5`. The test
writes synthetic entries to all 75 ranks.
