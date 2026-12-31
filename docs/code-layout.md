# Code layout

| Folder | Contents | Built by |
| --- | --- | --- |
| [core](../core) | Combat, simulation, arcade CPU, shared drawing | Desktop, N64 |
| [runtime](../runtime) | Match flow, menus, records, movies, projected stages | Desktop, N64 |
| [platform/desktop/game](../platform/desktop/game) | Desktop stages, audio, rendering | Desktop |
| [platform/desktop/ki2](../platform/desktop/ki2) | KI2 stages | Desktop |
| [platform/desktop](../platform/desktop) (`shared`, `macos`, `linux`, `windows`) | Windowing, input, I/O, build rules | Desktop |
| [platform/n64/src](../platform/n64/src) | N64 game, renderer, audio, storage | N64 |

- Desktop game file list: [sources.mk](../platform/desktop/game/sources.mk).
- Boundary check (`core/`, `runtime/`, N64 free of desktop code): [check_runtime_boundaries.py](../tools/dev/check_runtime_boundaries.py).
- [tools](../tools): `assets` (extract/convert), `build` (package), `verify` (compare/measure), `dev` (repo checks), [ki-builder](builder-development.md#source-guide) (app, CLI and native setup), [docker](../tools/docker/) (toolchain + ROM build). N64 tools live in [platform/n64/tools](../platform/n64/tools).

## Includes

- Quoted includes are relative to the current directory or repo root (e.g. `"core/combat/combat.h"`).
- Generated headers use `"build/generated/..."` (or plain name from build dir).
- `core/generated/` is built from arcade ROMs via [core_tables.mk](../tools/assets/core_tables.mk) and gitignored (only hand-written `fighter_cinematics.h` is tracked).
- Each platform provides `<ki_platform.h>`; N64 builds also select `session_hooks.h` and `boot_policy.h` directories.
- **No N64 `#ifdef`s in shared code.** Put N64 overrides at the matching path under [platform/n64/src/policy](../platform/n64/src/policy) (`common` for all N64 builds, `game` for game-only), which N64 puts ahead of repo root in the include path.

## Combat and simulation

[game.c](../core/game/game.c) drives [combat.c](../core/combat/combat.c) and [simulation.c](../core/simulation/simulation.c): prepare → simulate → resolve. Actor hooks interleave with motion and script execution; ground sampling precedes walking; coupled finalization runs after both actors unless deferred. Preserve execution order, previous vs. current state, integer widths, and expression order when moving code.

`.inc` files under `core/combat/` and `core/simulation/` are private sections included by their owning `.c` file — keep include order and compile the owning `.c` file once.

## Stages

- KI1 canonical list (code name, arcade ID, menu label): [core/stages.h](../core/stages.h). Compare with `KI1_STAGE_*`, never raw integers.
- Desktop order: [desktop_stages.h](../platform/desktop/game/desktop_stages.h). KI2 IDs: [ki2_stages.h](../platform/desktop/ki2/ki2_stages.h) (simulated as Mountain Temple).
- [check_stages.py](../tools/dev/check_stages.py) validates stage tables and rejects integer stage comparisons. Assets, saves, logs, and flags retain legacy stage names.

## Projected stages

[Desktop](../platform/desktop/game/projected_draw.c) and [N64](../platform/n64/src/arenas/projected/n64_projected_draw.c) share [runtime/projected_draw](../runtime/projected_draw) (`assets.inc`, `materials.inc`, `sort.inc`, `backgrounds.inc`). Preserve traversal order, shared-edge orientation, clipping, loader bounds, and read-only input buffers.

## Audio

[Desktop](../platform/desktop/game/audio.cpp) and [N64](../platform/n64/src/audio/audio.cpp) share the [vendored DCS decoder](../third_party/dcs/README.md). Physical output timing needs hardware verification.

[ultra64_timing.h](../runtime/ultra64_timing.h) records arcade v1.5d scene 83 cadence: 92 displayed frames over 420 ticks.

## N64 main loop

[main.c](../platform/n64/src/runtime/main.c) includes [runtime/loop/*.inc](../platform/n64/src/runtime/loop) in order (kept inlined so session hooks and debug menu share state):

| Section | Role |
| --- | --- |
| `boot.inc` | Devices, memory, initial assets, front-end init |
| `controllers.inc` | Poll both pads once per frame |
| `player_menu.inc`, `practice_requests.inc`, `practice.inc` | Pause, Options, Practice |
| `debug_menu.inc`, `debug_shortcuts.inc` | Z+Start menu and Z shortcuts |
| `session_tick.inc`, `stage_session.inc` | Front-end ticks, arena loads, match start |
| `fight_ticks.inc`, `tick_audio.inc` | Due game ticks and audio |
| `frontend_frame.inc`, `opening_picture.inc` | Menus, movies, ladder |
| `fight_frame.inc`, `fight_stage.inc`, `fight_hud.inc` | Fight rendering and display |

- `GameLoop` and `GameFrame` ([loop_state.h](../platform/n64/src/runtime/loop/loop_state.h)) live on `main()`'s stack to save heap.
- [game_state.h](../platform/n64/src/runtime/loop/game_state.h) holds game and debug-menu state.
- Keep clock reads, audio service, and RDP/RSP work in order.

## N64 fighter renderer

[raw_fighters.c](../platform/n64/src/render/fighters/raw_fighters.c) includes [raw_fighters/*.inc](../platform/n64/src/render/fighters/raw_fighters) in order (caches, frame prep, state, tint, bodies, glow, shadow spans, effects, memory). Keep the include order.

## Practice Combo Challenges

[combo_challenges.c](../runtime/combo_challenges.c) seeds fights via controller recordings and small setup params (no serialized arcade scene data). Shared controller runs drive both fighters in Watch and the dummy in Try; platforms own Practice checkpoints and completion storage.

## N64 diagnostics

Under [platform/n64/src/diagnostics](../platform/n64/src/diagnostics), compiling out in normal builds. Scripted runs use [session_hooks.h](../platform/n64/src/diagnostics/session/session_hooks.h). Build settings live in [game.mk](../platform/n64/mk/profiles/game.mk) and [diagnostics.mk](../platform/n64/mk/profiles/diagnostics.mk). See [Diagnostics](../platform/n64/diagnostics.md#add-a-diagnostic).

## Verification

Start with `gmake test-unit`. See [Testing](testing.md), [arcade reference suite](../tests/reference/README.md), and the [PC](../BUILD.md) and [N64](../N64.md) build guides.
