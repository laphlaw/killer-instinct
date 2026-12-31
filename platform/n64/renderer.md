# N64 rendering architecture

[N64 overview](README.md)

Fighters are 2D sprites across all 17 arenas: 11 pre-rendered warped backgrounds, 2 layered stages, and 4 projected 3D stages. Custom renderers draw most stages; Tiny3D draws Chicago Rooftop fall tower walls, opening logos, and the loading screen Rare badge.

## Frame scheduling and display

[fight_ticks.inc](src/runtime/loop/fight_ticks.inc) runs fixed-step simulation and audio even when a display frame repeats. [fight_frame.inc](src/runtime/loop/fight_frame.inc) overlaps CPU fighter prep with RSP/RDP background work, syncing cache before handoffs. HUD draws last.

| Unit | Role |
| --- | --- |
| CPU | Simulation, camera, frame selection, stage projection, some sprites/HUD |
| RSP | Background decode/warp, fighter sprite unpack, Tiny3D vertex transform |
| RDP | Textured triangles, blits, palettes, blending |
| VI | Scans out active framebuffer |

Framebuffers are 320 × 240 RGBA16 (150 KiB), up to 3 buffers ([flat_display.h](src/render/display/flat_display.h): drawing, scanout, optional pause snapshot).

## Stage renderers

Menu names and arcade IDs come from [core/stages.h](../../core/stages.h). Note the swapped code names for Eyedol's stages: **Coliseum** = ID 14 (`KI1_STAGE_LAVA_BRIDGE`), **Lava Bridge** = ID 20 (`KI1_STAGE_COLISEUM`).

### Pre-rendered views

Camera selects a stored view; motion maps (8 steps per map, [arena_catalog.h](src/arenas/arena_catalog.h), [src/arenas/flat/](src/arenas/flat/)) shift horizontal strips for parallax. Decoded backgrounds are cached while view/scroll match. Shifts round down to whole pixels by default to coalesce strip copies.

| Stage | ID | Views | Notes |
| --- | ---: | ---: | --- |
| Boxing Gym | 0 | 100 | 99 transitions |
| Castle Interior | 1 | 100 | 99 transitions, different camera scale |
| Chicago Alley | 2 | 100 | Stops 1 step before invalid last-map endpoint |
| Mountain Temple | 3 | 100 | Overlaps fighter prep with background copy |
| Castle Entrance | 4 | 91 | 89 motion maps, clamped at end |
| Tiger Shrine | 10 | 100 | Faster view advance than Mountain Shrine |
| Mountain Shrine | 11 | 100 | Slowest scroll rate |
| Altar | 12 | 100 | Fastest scroll rate |
| Skull Chamber | 13 | 20 | Wraps around |
| Coliseum | 14 | 100 | 99 transitions |
| Industrial Warehouse | 15 | 100 | Dedicated RSP row-shift for screen shake |

### Layered scenery

[src/arenas/layered/](src/arenas/layered/) draws panorama, rear bridge, fighters, then front bridge:
- **Canyon (ID 5, [canyon/](src/arenas/canyon/)):** RDP horizon, rocks, tiled deck; rear ropes behind fighters, front ropes in front.
- **Lava Bridge (ID 20, [coliseum/](src/arenas/coliseum/)):** panorama, plasma, deck, rear supports behind fighters; front rail in front.

### Projected geometry

[projected_rdp.c](src/arenas/projected/projected_rdp.c) transforms stage geometry and submits textured triangles via libdragon:
- **Castle Rooftop (ID 6, [castle_rooftop/](src/arenas/castle_rooftop/)):** roof/towers over sky/trees; separate passes for spires, bats, lightning, flash.
- **Chicago Rooftop (ID 7, [chicago_rooftop/](src/arenas/chicago_rooftop/)):** shared rooftop renderer during fights; Tiny3D during falls (repeats tower walls up to 9× with arcade-order depth via [patched local Tiny3D](third_party/tiny3d/README.md), restoring default depth mode on release).
- **Desert Rooftop (ID 8, [projected_adapter.c](src/arenas/projected/projected_adapter.c)):** compact roof/wall mesh over panorama + flying objects/effects.
- **Sky Platform (ID 9, [sky_platform/](src/arenas/sky_platform/)):** platform over packed sky; deck can occlude falling fighters; separate fall backdrop/overlay.

## Fighter sprites, shadows, and HUD

- **Cache ([raw_fighters.c](src/render/fighters/raw_fighters.c)):** two 152 KiB slots per player (oversized groups stream individual frames); shared 16 KiB page cache for finisher bodies/glows.
- **Drawing ([backend.c](src/render/fighters/backend.c), [body.inc](src/render/fighters/raw_fighters/body.inc)):** RLE horizontal runs; RSP unpacks indices and RDP applies palette/mirroring on eligible frames, with CPU edge blending and direct fallback for scaling/clipping.
- **Shadows & effects ([shadow_spans.inc](src/render/fighters/raw_fighters/shadow_spans.inc)):** ground shadow spans; separate passes for frost, glow, embers, hit particles. Opaque full-screen flashes skip background and fighters.
- **HUD ([hud_painter.c](src/render/hud/hud_painter.c)):** batched draws, cached combo-text glyphs; stays visible during flashes.

## Shadow trail calibration

Playable builds read the [shadow trail table](assets/shadow_trail_profile.h)
directly. It tells the renderer which afterimages to keep for a given sequence
of fighter poses. Building a ROM does not replay fights.

After changing pose numbering, trail selection or the calibration fights,
prepare the N64 assets following the [developer setup](setup.md#build-the-game). From the repo root,
run `gmake check-shadow-profile` to compare the calibrated result with the
checked-in table. If the change is intentional, run `gmake update-shadow-profile`
and review the diff. Both commands use a host C compiler and cache their work
under `build/shadow-profile/`.

Only the numeric pose identifiers, record offsets and keep masks in this header
are covered by the [repository exception](../../CONTRIBUTING.md). Keep the
profiler, inputs and intermediate results out of commits.

## Opening and loading screens

- [arcade_opening.c](src/frontend/media/arcade_opening.c) loads Rare, Nintendo, Ultra 64, and KI 3D logos one at a time via Tiny3D; other movies stream from cartridge ([cart64_movies.c](src/frontend/media/cart64_movies.c)).
- During stage decompression, the spinning Rare badge records into a spare framebuffer region so Tiny3D memory can be freed before loading completes.

See [optimizations.md](optimizations.md) and [startup_values.json](tests/startup_values.json).
