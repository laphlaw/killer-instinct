# N64 rendering architecture

The N64 port draws fighters as animated 2D sprites in all 17 arenas.
Eleven arenas use pre-rendered backgrounds that warp as the camera moves,
two use layered scenery, and four use projected 3D geometry.

The port uses its own renderer for most stage geometry. Tiny3D draws the
tower walls during Chicago Rooftop falls, the opening logos and the
spinning Rare badge on loading screens.

## Frame scheduling and display

The [fight loop](src/runtime/loop/fight_ticks.inc) processes input, combat,
animation and audio at fixed intervals. The simulation continues even
when the display repeats a frame.

| Hardware | Rendering responsibilities |
| --- | --- |
| CPU | Runs the game, positions the camera, selects animation frames, projects stage geometry and draws some sprites and HUD elements directly into memory. |
| Reality Signal Processor (RSP) | Runs small programs that decode backgrounds, unpack fighter sprites and transform Tiny3D vertices. |
| Reality Display Processor (RDP) | Draws textured triangles, copies image regions, applies palettes and blends pixels into the framebuffer. |
| Video Interface (VI) | Reads the active framebuffer and generates the video signal. |

The [frame renderer](src/runtime/loop/fight_frame.inc) overlaps CPU
preparation of fighter sprites with background rendering on the RSP and
RDP. It synchronizes access to shared buffers and updates the CPU cache
before processors exchange data. Each stage defines the draw order for
scenery, fighters and effects. The HUD draws over the completed scene.

Each 320 × 240 framebuffer uses 16-bit color and occupies 150 KiB. The game
uses up to [three display buffers](src/render/display/flat_display.h).
The renderer draws into one buffer while the VI reads another. The third
can hold a snapshot for the pause menu.

## Stage renderers

The tables use [menu names and arcade IDs](../../core/stages.h). Eyedol's
two stages have opposite names in the code. **Coliseum** is ID 14
(`KI1_STAGE_LAVA_BRIDGE`), and **Lava Bridge** is ID 20
(`KI1_STAGE_COLISEUM`).

### Pre-rendered views

The camera position selects a stored background view. Between views,
a motion map specifies the horizontal displacement of each image strip.
Different displacements create parallax. The renderer reuses the decoded
background while the view and scroll position remain unchanged.

The [arena catalog](src/arenas/arena_catalog.h) sets how far the camera
moves for each scroll step. The [background decoder](src/arenas/flat/)
uses eight steps per motion map. By default it rounds shifts down to
whole pixels so adjacent strips can share a copy command.

| Stage | ID | Stored views | Camera and background behavior |
| --- | ---: | ---: | --- |
| Boxing Gym | 0 | 100 | The camera pans through 99 transitions between views. |
| Castle Interior | 1 | 100 | Uses the same 99 transitions with a different camera scale. |
| Chicago Alley | 2 | 100 | Stops one step short of the invalid endpoint of the last map. |
| Mountain Temple | 3 | 100 | Can prepare fighter sprites during the background copy. |
| Castle Entrance | 4 | 91 | Uses 89 motion maps and clamps the scroll at the end of that range. |
| Tiger Shrine | 10 | 100 | Advances through views faster than Mountain Shrine for the same camera travel. |
| Mountain Shrine | 11 | 100 | Has the slowest scroll rate of the eleven stages. |
| Altar | 12 | 100 | Has the fastest scroll rate of the eleven stages. |
| Skull Chamber | 13 | 20 | Wraps around to the start instead of stopping at the last view. |
| Coliseum | 14 | 100 | Uses the strip warp for the 99 transitions between views. |
| Industrial Warehouse | 15 | 100 | During screen shake, a dedicated RSP routine shifts rows of the cached image. |

### Layered scenery

The [layered renderer](src/arenas/layered/) draws the panorama and bridge
separately so they can scroll at different rates. It draws the fighters
between the rear and front layers of the bridge.

| Stage | ID | Scene composition |
| --- | ---: | --- |
| [Canyon](src/arenas/canyon/) | 5 | The RDP draws the horizon, rocks and tiled wooden deck. Rear ropes sit behind the fighters and front ropes cross over them. |
| [Lava Bridge](src/arenas/coliseum/) | 20 | The panorama, plasma, deck and rear supports sit behind the fighters. The front rail covers the near edge. |

### Projected geometry

The [projected renderer](src/arenas/projected/projected_rdp.c) transforms
stage geometry using the current camera position and orientation. It
submits textured triangles to the RDP through libdragon and combines
them with background images, sprites and foreground overlays.

| Stage | ID | Scene composition |
| --- | ---: | --- |
| [Castle Rooftop](src/arenas/castle_rooftop/) | 6 | Draws the roof and towers against the sky and trees. Spires, bats, lightning bolts and the full-screen flash have separate passes. |
| [Chicago Rooftop](src/arenas/chicago_rooftop/) | 7 | Uses the shared rooftop renderer during fights. The fall switches to Tiny3D for the repeating tower walls. |
| [Desert Rooftop](src/arenas/projected/projected_adapter.c) | 8 | Draws a compact roof and wall mesh over a panorama, with separate flying objects and screen effects. |
| [Sky Platform](src/arenas/sky_platform/) | 9 | Draws the platform over a packed sky image. During a fall the deck can hide a fighter, and the descent uses a separate backdrop and overlay. |

### Chicago Rooftop fall rendering

During a fall, the [rooftop renderer](src/arenas/chicago_rooftop/chicago_rooftop_painter.c)
repeats the tower walls up to nine times. Tiny3D projects the vertices on
the RSP to reduce CPU load. The renderer assigns each surface a depth
based on the arcade game's draw order. It can then group triangles by
texture without changing which surfaces obscure others.

The build [patches a local copy of Tiny3D](third_party/tiny3d/README.md)
to support this depth calculation. The rooftop renderer restores the
default depth mode on release because the logos share the same library.

## Fighter sprites

Each animation frame supplies a pre-rendered pose. The camera determines
the sprite's screen position and scale.

### Animation cache

The [fighter cache](src/render/fighters/raw_fighters.c) has two 152 KiB
slots per player. For animation groups larger than a slot, the game can
load individual frames. Finishers share a cache of 16 KiB artwork pages
for fighter bodies and glows.

### Sprite drawing

Fighter sprites store horizontal runs of visible pixels and skip transparent
gaps. On eligible frames, the [fighter backend](src/render/fighters/backend.c)
uses the RSP to unpack color indices. The RDP applies the player's palette
and mirrors the sprite according to the fighter's facing direction.
The CPU blends edge pixels and can
[draw the runs directly](src/render/fighters/raw_fighters/body.inc)
when scaling or clipping requires it.

## Shadows, effects and HUD

The [shadow renderer](src/render/fighters/raw_fighters/shadow_spans.inc)
blends visible spans into the ground. Separate passes draw Glacius's
frost and glow, Cinder's embers and hit particles. The renderer can skip
the background and fighters when an opaque flash covers the scene.

The [HUD renderer](src/render/hud/hud_painter.c) batches draw commands
and reuses decoded letters during combo text animations. Health bars and
other indicators remain visible during flashes.

## Opening and loading screens

The [opening player](src/frontend/media/arcade_opening.c) loads the Rare,
Nintendo, Ultra 64 and Killer Instinct logo models one at a time. Tiny3D
draws them in real time. Other sequences use
[video frames stored on the cartridge](src/frontend/media/cart64_movies.c).

During stage decompression, the game draws the rotating Rare badge over
the previous screen. If a spare framebuffer is available, the game records
the region containing the badge. Replaying those frames allows the game
to release the 3D renderer's memory before loading finishes.

See [N64 optimizations](optimizations.md) for the tradeoffs in speed,
memory and picture quality, and [renderer defaults](tests/startup_values.json)
for the settings used at startup.
