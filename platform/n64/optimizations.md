# N64 optimizations

## Contents

- [N64-00 · Framebuffer bandwidth and cartridge reads](#n64-00)
- [N64-01 · Nearest whole-pixel background sampling](#n64-01)
  - [N64-01a · Supported arenas and fallback](#n64-01a)
  - [N64-01b · Tinted backdrop cache](#n64-01b)
- [N64-02 · Arena renderers](#n64-02)
- [N64-03 · Frame scheduling and cache ownership](#n64-03)
- [N64-04 · Fighters, effects and HUD](#n64-04)
- [N64-05 · Animation loading](#n64-05)
  - [N64-05a · Loading individual poses](#n64-05a)
- [N64-06 · Cartridge space and audio](#n64-06)
- [N64-07 · Performance checks](#n64-07)

<a name="n64-00"></a>

## N64-00 · Framebuffer bandwidth and cartridge reads

The port renders at 320 × 240 in 16-bit color. A framebuffer takes
150 KiB, so a full-screen tint that reads and rewrites every pixel moves
300 KiB. The renderer reuses tinted backgrounds and can combine tinting
with the background draw when the camera moves.

A No Mercy is a finishing move. One frame of a finisher can introduce
new artwork for both the attacker and the opponent's reaction. Loading
and decompressing both at once can make that frame take longer to draw.

<a name="n64-01"></a>

## N64-01 · Nearest whole-pixel background sampling

Flat arenas use pre-rendered background images. As the camera moves
between views, a motion map specifies how far to shift each strip of
the image. The full decoder uses a second image for positions halfway
between pixels.

Whole-pixel sampling rounds each shift down. A shift of 2.5 pixels
becomes 2, so adjacent strips with shifts of 2 and 2.5 can share one
copy command. The renderer also skips generating the interior of the
half-pixel image. The displacement is at most half a pixel, which can
make high-contrast edges shimmer during slow pans.
[Background warp code](src/arenas/flat/flat_copy_stage.c)

<a name="n64-01a"></a>

### N64-01a · Supported arenas and fallback

Whole-pixel sampling is the default for the eleven supported flat
arenas. The renderer checks the arena ID, asset size and fingerprint
before enabling it. Unrecognized flat assets use the full decoder.
Changing the sampling mode invalidates the cached view.
[Sampler selection](src/arenas/flat/nearest_adapter.c)

<a name="n64-01b"></a>

### N64-01b · Tinted backdrop cache

Whole-pixel sampling still uses the half-pixel image's edge pixels.
Once the renderer no longer needs the interior for warp commands, that
memory can hold a tinted copy of the entire background.

The renderer reuses the copy while the view and tint stay the same.
Fade steps that produce the same packed color subtraction can share
a copy. During vertical shake, the renderer shifts the cached image and
tints only the rows exposed at the edge. If the view or tint keeps
changing, eligible draws combine background sampling and tinting in
one pass. [Flat arena renderer](src/arenas/flat/flat_copy_stage.c)

<a name="n64-02"></a>

## N64-02 · Arena renderers

| Renderer | How it saves work |
| --- | --- |
| [Flat](src/arenas/flat/) | Keeps a decoded background while the view and scroll position match. The Reality Signal Processor (RSP) gathers source blocks and the warp groups adjacent strips that share a shift. |
| [Projected](src/arenas/projected/) | Draws textured geometry on the Reality Display Processor (RDP). Desert Rooftop uses simpler geometry. Chicago Rooftop limits the work spent on the monitor image and sky glows. |
| [Layered](src/arenas/layered/) | Draws scenery in separate layers. Canyon fits deck tiles into texture memory and draws rocks, deck and horizon on the RDP. The default settings omit some moving scenery. |

[Renderer defaults by arena](tests/startup_values.json)

<a name="n64-03"></a>

## N64-03 · Frame scheduling and cache ownership

- The game processes input, simulation and audio on fixed updates
  before presenting the next frame. A late picture can stay on screen
  longer while the simulation and audio continue to advance.
  [Fight update loop](src/runtime/loop/fight_ticks.inc)
- The CPU prepares fighter poses while the RSP warps a background or
  the RDP copies one. The fight loop waits for the result when the
  next draw needs it. [Fight rendering loop](src/runtime/loop/fight_frame.inc)
- The renderer uses up to three display buffers. The third can hold a
  pause snapshot while the other two remain available for drawing.
  [Display buffering](src/render/display/flat_display.h)
- The CPU invalidates stale cache entries before reading pixels written
  by a coprocessor. It batches writeback so subsequent draws see the
  CPU's updates. [CPU cache operations](src/render/controls/cpu_render_controls.c)
- The RSP copies rows between surfaces with different strides and
  converts pixel formats where needed. Drawing directly in the display's
  RGBA16 format avoids a full-frame conversion on paths that support it.
  [Display helpers](src/render/display/)

<a name="n64-04"></a>

## N64-04 · Fighters, effects and HUD

- **Fighters and shadows.** The RSP can draw fighter sprites. Clipping
  visible runs before blending them cuts per-pixel checks and avoids
  expanding the offscreen parts of enlarged sprites.
  [Fighter rendering](src/render/fighters/backend.c) ·
  [Scaled sprite and shadow drawing](src/render/fighters/raw_fighters/shadow_spans.inc)
- **Screen tints.** The RSP applies packed color subtraction in groups
  of four pixels, preserving the borrow between pixels within each group.
  A subtraction that turns every possible input black can use a single
  opaque RDP fill. [RSP tint](src/render/effects/rsp_effect_tint.S) ·
  [Tint and fill selection](src/render/fighters/raw_fighters/tint.inc)
- **Opaque flashes.** A flash that covers the entire scene lets the
  renderer skip painting the background and fighters. Health bars and
  other on-screen indicators still draw on top.
  [Fight rendering loop](src/runtime/loop/fight_frame.inc)
- **Particles.** The default settings reduce blood and Cinder's ambient
  embers to half density. [Renderer defaults](tests/startup_values.json)
- **Heads-up display (HUD).** The renderer batches HUD draws and reuses
  decoded letter shapes while combo text animates onto the screen.
  The HUD can draw into a framebuffer the CPU already holds, sharing
  its cache writeback. [HUD drawing](src/render/hud/hud_painter.c) ·
  [HUD batching](src/render/hud/hud_batch.h)

<a name="n64-05"></a>

## N64-05 · Animation loading

Ordinary animation groups load directly from the cartridge into two
152 KiB slots per player. Animations that exceed a slot's capacity can
load through a smaller window that holds the frames needed for the draw.
Character selection reuses the four slots for its background images.
[Fighter cache](src/render/fighters/raw_fighters.c) ·
[Frame window](src/render/fighters/cinematic_frame_window.h) ·
[Character selection memory](src/render/fighters/raw_fighters/memory.inc)

Finisher artwork is stored in independently compressed 16 KiB pages.
A nine-page cache serves both fighter body and glow frames, discarding
the least recently used page when it fills. The asset packer uses LZ4
for selected pages that benefit from faster decoding and Zstandard for
denser storage elsewhere. It considers the frames used by the attacker
and by each opponent's reaction.

Timeout bodies share one color per horizontal pair within each run. This
preserves silhouettes, row positions and every animation slot. Orchid shares
artwork between a timeout and a finisher, so the packer stores a separate
timeout copy to keep the finisher at full detail.

The packer can split a body page into two Zstandard frames. One stores run counts,
edge flags, skips and widths. The other stores colors and any partial rows
or headers. The decoder rebuilds the original rows in the input buffer
after decompression, then swaps that buffer into the cache. All nine slots
remain available. Ordinary fight sprites still load directly.
[Page cache](src/io/fighter_bank.c) · [Page packing](tools/packaging/fighter_pages.py)

<a name="n64-05a"></a>

### N64-05a · Loading individual poses

Some finishing moves draw a separate sprite using one frame from a
fighter animation. For example, Cinder's Lava Pool draws the pool
using a pose from a larger animation group. Loading the group for that
one frame can evict artwork the fighters still need. The renderer reads
the requested pose directly for this kind of effect where supported.
[Effect pose loading](src/render/fighters/raw_fighters/effects.inc)

<a name="n64-06"></a>

## N64-06 · Cartridge space and audio

- **Arena data.** Compressed camera maps occupy spare bits in ordinary
  fighter sprites. Recovering the maps adds work at stage load and frees
  cartridge space for animation art. Stage-fall backgrounds decompress
  in place to limit temporary memory.
  [Camera map packing](tools/packaging/arena_storage.py) ·
  [Stage-fall cache](src/arenas/fall_cache.c)
- **Music.** Boxing Gym and Mountain Temple music data uses independently
  compressed pages. The reader reconstructs the original bytes in two
  8 KiB slots so the decoder can use its existing offsets. The cartridge
  space savings help fit more LZ4 animation pages.
  [Music packing](tools/packaging/playable_audio.py) ·
  [Music page reader](src/audio/boxing_gym_native_audio.c)
- **Audio playback.** The audio cache loads cartridge data by page.
  Streamed cues use logarithmic PCM to save space. The mixer uses the
  RSP for an inverse transform, sharing the processor with graphics.
  [Audio page cache](src/audio/audio_rom_cache_policy.h) ·
  [RSP audio transform](src/audio/audio_ifft_rsp.c)
- **Movies.** Attract and versus footage stream from MPEG-1 encodes.
  The opening draws 3D logos from models. [Cartridge media](README.md#cartridge-media)

<a name="n64-07"></a>

## N64-07 · Performance checks

Compare the same arena, fighters, inputs and camera motion. For background
sampling, check slow pans, high-contrast edges and camera shake. For
finishers, measure both the longest frame on first use and the rate
across the move. Repeating a move with the artwork still cached can hide
a first-use delay. [No Mercy baseline](tests/performance/no-mercy-baseline.md)

Start in the Ares emulator. Report component timings, Ares frame rates
and physical N64 measurements separately.
[Ares frame checks](README.md#check-frames) ·
[Speed and size checks](README.md#check-speed-and-size) ·
[Physical N64 verification](README.md#verify-on-physical-n64)
