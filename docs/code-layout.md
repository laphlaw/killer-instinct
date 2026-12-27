# Code layout

| Folder | What it holds | Built by |
| --- | --- | --- |
| [core](../core) | Combat, simulation, arcade CPU and shared drawing | Desktop and N64 |
| [runtime](../runtime) | Match flow, menus, records, movies and projected stages | Desktop and N64 |
| [platform/desktop/game](../platform/desktop/game) | Stages, audio and drawing | Desktop |
| [platform/desktop/ki2](../platform/desktop/ki2) | KI2 stages | Desktop |
| [platform/desktop](../platform/desktop) `shared`, `macos`, `linux`, `windows` | Windows, input, files and build rules | Desktop |
| [platform/n64/src](../platform/n64/src) | N64 game, renderer, audio and storage | N64 |

[sources.mk](../platform/desktop/game/sources.mk) lists the desktop game files.
[check_runtime_boundaries.py](../tools/dev/check_runtime_boundaries.py) keeps
`core/`, `runtime/` and the N64 build free of desktop code.

Tools are grouped in [tools](../tools): `assets` extracts and converts, `build`
packages, `verify` compares and measures, and `dev` checks the checkout.
[KI Builder](../tools/ki-builder/) contains the Mac app, and
[tools/docker](../tools/docker/) contains the toolchain definition and ROM build script.
N64 tools are in [platform/n64/tools](../platform/n64/tools).

## Includes

A quoted include names a file in the same folder or gives its path from the
repository root, such as `"core/combat/combat.h"`. Generated headers use
`"build/generated/..."`, or a plain name when the build directory holds them.
The core's tables are in `core/generated`: the build makes them from your ROM
files with the rules in [core_tables.mk](../tools/assets/core_tables.mk), and
Git ignores them. Only the hand-written `fighter_cinematics.h` there is tracked.
Each platform has its own `<ki_platform.h>`, and an N64 build selects its
`session_hooks.h` and `boot_policy.h` folders.

Shared code has no N64 conditionals. Where the N64 needs its own version, shared
code includes a small policy header with the portable one, and an N64 build puts
[src/policy](../platform/n64/src/policy) ahead of the repository root so that the
file at the same path replaces it. `common` applies to every N64 build and `game`
to the game only.

## Combat and simulation

[Game ticks](../core/game/game.c) coordinate
[combat](../core/combat/combat.c) and
[simulation](../core/simulation/simulation.c). Combat advances preparation,
simulation, and resolution in order. Actor hooks are interleaved with each
fighter's motion and script work. Ground sampling precedes walking, and
coupled finalization follows both actors unless the caller defers it. Preserve
the order, the distinction between previous and current state, and the
arithmetic widths and expression order when moving code.

The combat and simulation `.inc` files are private implementation sections
included by their owning C file. Keep the include order and compile the owning
C file once. The command, [collision](../core/combat/collision.inc), and
projectile paths share the generated combat tables and match-owned state.

## Stages

[core/stages.h](../core/stages.h) lists the KI1 stages: code name, arcade ID and
menu label. Stage code uses that code name and compares with `KI1_STAGE_*`. The
desktop keeps its own order in
[desktop_stages.h](../platform/desktop/game/desktop_stages.h) and KI2's IDs in
[ki2_stages.h](../platform/desktop/ki2/ki2_stages.h). The simulation runs every
KI2 stage as Mountain Temple.

Assets, saved settings, content files, log text and build flags keep older
stage names. [check_stages.py](../tools/dev/check_stages.py) checks the stage
tables and content files against the lists, and rejects comparing a stage with
a number.

## Projected stages

[Desktop projected drawing](../platform/desktop/game/projected_draw.c) and the
[N64 renderer](../platform/n64/src/arenas/projected/n64_projected_draw.c) own their
platform drawing entry points and share the sections in
[runtime/projected_draw](../runtime/projected_draw). Start with
[asset decoding](../runtime/projected_draw/assets.inc),
[material fills](../runtime/projected_draw/materials.inc),
[sorting](../runtime/projected_draw/sort.inc), and
[backgrounds](../runtime/projected_draw/backgrounds.inc).
Preserve traversal order, shared-edge orientation, clipping, and loader
bounds. Keep input asset buffers read-only.

## Audio

The [desktop audio code](../platform/desktop/game/audio.cpp) and
[N64 audio code](../platform/n64/src/audio/audio.cpp) use the
[vendored DCS decoder](../third_party/dcs/README.md). Host decoder comparisons
cover the supplied streams and cache behavior. Physical output timing and
continuity need hardware verification.

[Ultra 64 timing](../runtime/ultra64_timing.h) records the arcade v1.5d
default CPU scene 83 cadence of 92 displayed frames over 420 ticks. Other
attract-media timing needs its own source evidence.

## N64 main loop

[main.c](../platform/n64/src/runtime/main.c) starts the game and runs one frame
at a time. Its steps are sections in
[runtime/loop](../platform/n64/src/runtime/loop), compiled into `main.c` so that
they inline and the session hooks and the debug menu reach their state. Keep the
include order.

| Section | Step |
| --- | --- |
| `boot.inc` | Devices, memory, first assets and front end initialization |
| `controllers.inc` | Both pads, once a frame |
| `player_menu.inc`, `practice_requests.inc`, `practice.inc` | Pause, Options and Practice |
| `debug_menu.inc`, `debug_shortcuts.inc` | Z+Start menu and the other Z shortcuts |
| `session_tick.inc`, `stage_session.inc` | Front end ticks, arena loads and new fights |
| `fight_ticks.inc`, `tick_audio.inc` | The game ticks that are due and their audio |
| `frontend_frame.inc`, `opening_picture.inc` | Menus, movies and the ladder |
| `fight_frame.inc`, `fight_stage.inc`, `fight_hud.inc` | Drawing and showing the fight |

[loop_state.h](../platform/n64/src/runtime/loop/loop_state.h) holds `GameLoop`,
which outlives a frame, and `GameFrame`, which one frame's steps share. They live
on the stack of `main()`, because more static memory would leave less heap.
[game_state.h](../platform/n64/src/runtime/loop/game_state.h) holds the game and
the settings of the debug menu. Keep the order of clock reads, audio service and
RDP or RSP work when changing a step.

## N64 fighter renderer

[raw_fighters.c](../platform/n64/src/render/fighters/raw_fighters.c) holds the
fighter renderer's state. Its parts are sections in
[raw_fighters](../platform/n64/src/render/fighters/raw_fighters), compiled into it
in order so that they inline: caches, frame preparation, state, tint, bodies,
glow, shadow spans, effects and memory. Keep the include order.

## Practice Combo Challenges

[Combo Challenges](../runtime/combo_challenges.c) seeds the fight after the
platform binds its normal arena. The shared controller runs drive both fighters
in Watch and the dummy in Try. The platform owns the temporary Practice
checkpoint, rewind checkpoints and completion storage. The catalog uses
controller recordings and small setup parameters so the game can recreate its
starting positions without shipping serialized arcade-derived scene data.

## N64 diagnostics

Diagnostics live under [src/diagnostics](../platform/n64/src/diagnostics) and
reach game code through interfaces that compile out. Scripted runs use the
[session hooks](../platform/n64/src/diagnostics/session/session_hooks.h).
Build settings belong to
[game.mk](../platform/n64/mk/profiles/game.mk) and
[diagnostics.mk](../platform/n64/mk/profiles/diagnostics.mk). See
[adding a diagnostic](../platform/n64/diagnostics.md#add-a-diagnostic).

## Verification

Run `gmake test-unit` for shared and host-platform unit checks.
[Testing](testing.md) lists the other levels. The
[arcade reference suite](../tests/reference/README.md) uses optional private
captures. [Build instructions](../BUILD.md) cover platform and hardware checks.
