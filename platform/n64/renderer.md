# How Killer Instinct renders a frame on N64

Watch the ropes on Canyon. The far ropes pass behind the fighters while
the near ropes cross in front of them. The game draws the fighters as
2D sprites and places them between those layers. On Chicago Rooftop, the
same sprites stand on a floor made of textured triangles.

The port uses three ways to draw its 17 arenas. **Eleven warp pre-rendered
images, two combine layers, and four project 3D geometry.** Only the fall
from Chicago Rooftop uses Tiny3D for stage geometry. The opening logos and
the Rare loading badge also use Tiny3D.

## From a game tick to the TV

The [fight loop](src/runtime/loop/fight_ticks.inc) advances input, combat,
animation and audio on fixed ticks. Rendering runs on its own schedule.
If a picture takes longer to draw, the previous one can stay on screen
while the game advances.

| Hardware | Work it does during a fight |
| --- | --- |
| CPU | Runs the game, positions the camera, selects animation frames, projects stage geometry and draws some sprites and HUD elements directly into memory. |
| Reality Signal Processor (RSP) | Runs small programs that decode backgrounds, unpack fighter sprites and transform Tiny3D vertices. |
| Reality Display Processor (RDP) | Draws textured triangles, copies image regions, applies palettes and blends pixels into the framebuffer. |
| Video Interface (VI) | Reads the displayed framebuffer and sends the picture to the TV. |

The [frame renderer](src/runtime/loop/fight_frame.inc) can prepare the
next fighter poses on the CPU while the RSP and RDP build the background.
It waits before another processor needs that work and keeps the CPU cache
in sync with memory. The stage decides where the fighters and effects fit
among the scenery. The HUD goes on top.

Each 320 × 240 picture uses 16-bit color and occupies 150 KiB. The game
uses up to [three display buffers](src/render/display/flat_display.h).
That lets it draw one picture while another is on screen, or keep a
snapshot for the pause menu.

## How each stage works

The tables use [menu names and arcade IDs](../../core/stages.h). Eyedol's
two stages have opposite names in the code. **Coliseum** is ID 14
(`KI1_STAGE_LAVA_BRIDGE`), and **Lava Bridge** is ID 20
(`KI1_STAGE_COLISEUM`).

### Pre-rendered views

On these stages, moving the camera changes which background image the
game uses. Between stored views, a motion map tells the renderer how far
to shift each strip of the picture. Strips that move by different amounts
give the impression of depth. The game reuses the resulting image while
the camera stays still.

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

The [layered renderer](src/arenas/layered/) can put scenery on either side
of the fighter draw. Both stages use a panorama for the distance and draw
the bridge separately, so the foreground can move relative to the horizon.

| Stage | ID | How the scene comes together |
| --- | ---: | --- |
| [Canyon](src/arenas/canyon/) | 5 | The RDP draws the horizon, rocks and tiled wooden deck. Rear ropes sit behind the fighters and front ropes cross over them. |
| [Lava Bridge](src/arenas/coliseum/) | 20 | The panorama, plasma, deck and rear supports sit behind the fighters. The front rail covers the near edge. |

### Projected geometry

The port has its own [projection and triangle drawing code](src/arenas/projected/projected_rdp.c).
It transforms the scene for the current camera and sends textured triangles
to the RDP through libdragon. This lets the floor and walls change shape
as the camera moves. Backdrops, sprites and foreground overlays fill in the
rest of the picture.

| Stage | ID | How the scene comes together |
| --- | ---: | --- |
| [Castle Rooftop](src/arenas/castle_rooftop/) | 6 | Draws the roof and towers against the sky and trees. Spires, bats, lightning bolts and the full-screen flash have separate passes. |
| [Chicago Rooftop](src/arenas/chicago_rooftop/) | 7 | Uses the shared rooftop renderer during fights. The fall switches to Tiny3D for the repeating tower walls. |
| [Desert Rooftop](src/arenas/projected/projected_adapter.c) | 8 | Draws a compact roof and wall mesh over a panorama, with separate flying objects and screen effects. |
| [Sky Platform](src/arenas/sky_platform/) | 9 | Draws the platform over a packed sky image. During a fall the deck can hide a fighter, and the descent uses a separate backdrop and overlay. |

### Why Chicago Rooftop switches to Tiny3D

During a fall, the camera can pass up to nine repeats of the tower walls.
Projecting them all on the CPU was expensive. Tiny3D moves that work to
the RSP. The [rooftop renderer](src/arenas/chicago_rooftop/chicago_rooftop_painter.c)
groups walls by texture and gives each surface a depth based on the
arcade game's draw order. This keeps the right wall in front even when
the game submits the triangles in a different order.

The build [patches a local copy of Tiny3D](third_party/tiny3d/README.md)
to support this depth rule. The rooftop renderer turns it off when it
finishes so the logos use normal 3D lighting and depth.

## Fighters, shadows and effects

All fighters use pre-rendered animation frames. Even on a 3D rooftop,
the camera changes a fighter's screen position and scale while the
animation selects the pose.

1. **Fetch the pose.** The [fighter cache](src/render/fighters/raw_fighters.c)
   has two 152 KiB slots per player. Larger animation groups can load
   just the needed frames. For finishers, the game decompresses artwork
   in 16 KiB pages and caches them for both bodies and glows.
2. **Draw the body.** The artwork describes horizontal runs of visible
   pixels, skipping transparent gaps. On eligible frames the
   [fighter backend](src/render/fighters/backend.c) uses the RSP to unpack
   color indices. The RDP looks up the player's palette and flips the
   image for the opposite facing. The CPU handles edge blending and can
   [draw the runs directly](src/render/fighters/raw_fighters/body.inc)
   when a pose needs a different scale or clipping treatment.
3. **Blend shadows and effects.** [Shadow drawing](src/render/fighters/raw_fighters/shadow_spans.inc)
   blends visible spans into the ground. Separate passes add effects such
   as Glacius's frost and glow, Cinder's embers and hit particles. An
   opaque flash can cover the whole fight, so the renderer can skip
   drawing the hidden scene.
4. **Draw the HUD.** The [HUD renderer](src/render/hud/hud_painter.c)
   batches draws and reuses decoded letters as combo text animates.
   Health bars and other indicators remain visible over a fight flash.

## Opening and loading screens

The [opening player](src/frontend/media/arcade_opening.c) loads the Rare,
Nintendo, Ultra 64 and Killer Instinct logo models one at a time. Tiny3D
draws them in real time. Other sequences use
[video frames stored on the cartridge](src/frontend/media/cart64_movies.c).

While a stage unpacks, the game draws the rotating Rare badge over the
previous screen. When a spare framebuffer is available, it records just
the corner containing the badge. It can then replay those pictures while
the game reclaims the 3D renderer's memory for the fight.

See [N64 optimizations](optimizations.md) for the tradeoffs in speed,
memory and picture quality, and [renderer defaults](tests/startup_values.json)
for the settings used at startup.
