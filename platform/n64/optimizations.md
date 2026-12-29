# N64 optimizations

[N64 overview](README.md)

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

- 320 × 240 RGBA16 = 150 KiB/framebuffer; a full-screen read-modify-write tint moves 300 KiB. The renderer caches tinted backdrops and fuses tinting with moving-background draws where eligible.
- Finisher frames can pull new attacker + victim art on the same tick, creating decode spikes.

<a name="n64-01"></a>

## N64-01 · Nearest whole-pixel background sampling

Rounds motion-map strip shifts down to whole pixels (e.g. 2.5 → 2) so adjacent strips share one copy command and the interior half-pixel buffer isn't needed. Tradeoff: up to 0.5 px shimmer on high-contrast edges during slow pans ([flat_copy_stage.c](src/arenas/flat/flat_copy_stage.c)).

<a name="n64-01a"></a>

### N64-01a · Supported arenas and fallback

Default on all 11 flat arenas after checking ID, asset size, and fingerprint; unrecognized assets fall back to full subpixel decode. Switching modes invalidates the cached view ([nearest_adapter.c](src/arenas/flat/nearest_adapter.c)).

<a name="n64-01b"></a>

### N64-01b · Tinted backdrop cache

Reuses the unused interior half-pixel buffer to cache a full tinted backdrop while view and packed tint match. Vertical shake shifts the cached copy and tints only newly exposed edge rows; moving tinted backdrops fuse sampling + tinting in one pass ([flat_copy_stage.c](src/arenas/flat/flat_copy_stage.c)).

<a name="n64-02"></a>

## N64-02 · Arena renderers

| Renderer | Optimizations |
| --- | --- |
| [Flat](src/arenas/flat/) | Caches decoded view; RSP gathers blocks; warps coalesce strips with equal shift |
| [Projected](src/arenas/projected/) | RDP textured triangles; simplified Desert Rooftop mesh; capped Chicago Rooftop monitor/sky-glow work |
| [Layered](src/arenas/layered/) | Canyon deck tiles fit TMEM; RDP draws rocks/deck/horizon; defaults omit some moving scenery |

Defaults: [startup_values.json](tests/startup_values.json).

<a name="n64-03"></a>

## N64-03 · Frame scheduling and cache ownership

- Fixed-step simulation/audio continues even if display repeats a frame ([fight_ticks.inc](src/runtime/loop/fight_ticks.inc)).
- CPU fighter prep overlaps RSP/RDP background work ([fight_frame.inc](src/runtime/loop/fight_frame.inc)).
- Triple buffering lets buffer 3 hold a pause snapshot ([flat_display.h](src/render/display/flat_display.h)).
- Explicit CPU cache invalidation/batched writeback around coprocessor handoffs ([cpu_render_controls.c](src/render/controls/cpu_render_controls.c)).
- RSP row copies / format conversions; direct RGBA16 paths skip full-frame conversion ([src/render/display/](src/render/display/)).

<a name="n64-04"></a>

## N64-04 · Fighters, effects and HUD

- **Fighters & shadows:** RSP sprite draw; pre-clip visible runs to skip offscreen work ([backend.c](src/render/fighters/backend.c), [shadow_spans.inc](src/render/fighters/raw_fighters/shadow_spans.inc)).
- **Screen tints:** RSP packed 4-pixel subtract; full-black fades collapse to one RDP fill ([rsp_effect_tint.S](src/render/effects/rsp_effect_tint.S), [tint.inc](src/render/fighters/raw_fighters/tint.inc)).
- **Opaque flashes:** skip background and fighters; draw HUD on top ([fight_frame.inc](src/runtime/loop/fight_frame.inc)).
- **Particles:** default half density for blood and Cinder embers ([startup_values.json](tests/startup_values.json)).
- **HUD:** batched draws, cached combo glyphs, draws into CPU-held buffer to share writeback ([hud_painter.c](src/render/hud/hud_painter.c), [hud_batch.h](src/render/hud/hud_batch.h)).

<a name="n64-05"></a>

## N64-05 · Animation loading

- Normal animations load directly from ROM into two 152 KiB slots per player (oversized groups stream via a smaller frame window; character select reuses all 4 slots). See [raw_fighters.c](src/render/fighters/raw_fighters.c), [cinematic_frame_window.h](src/render/fighters/cinematic_frame_window.h), [memory.inc](src/render/fighters/raw_fighters/memory.inc).
- Finisher art uses 16 KiB independently compressed pages in a 9-page LRU cache (LZ4 for hot pages, Zstd elsewhere; body pages can split run metadata and colors into two Zstd frames reconstructed in-place). See [fighter_bank.c](src/io/fighter_bank.c), [fighter_pages.py](tools/packaging/fighter_pages.py).
- Timeout bodies share 1 color per horizontal pixel pair per run (Orchid gets a separate timeout copy so her shared finisher stays full-detail).

<a name="n64-05a"></a>

### N64-05a · Loading individual poses

Single-frame finisher effects (e.g. Cinder's Lava Pool) read the needed pose directly instead of loading the whole animation group and evicting fighter art ([effects.inc](src/render/fighters/raw_fighters/effects.inc)).

<a name="n64-06"></a>

## N64-06 · Cartridge space and audio

- **Arena data:** compressed camera maps pack into spare bits of fighter sprites; stage-fall backgrounds decompress in place ([arena_storage.py](tools/packaging/arena_storage.py), [fall_cache.c](src/arenas/fall_cache.c)).
- **Music:** Boxing Gym and Mountain Temple tracks use compressed pages reconstructed into two 8 KiB slots ([playable_audio.py](tools/packaging/playable_audio.py), [boxing_gym_native_audio.c](src/audio/boxing_gym_native_audio.c)).
- **Audio:** paged ROM cache, logarithmic PCM for streamed cues, RSP inverse transform shared with graphics ([audio_rom_cache_policy.h](src/audio/audio_rom_cache_policy.h), [audio_ifft_rsp.c](src/audio/audio_ifft_rsp.c)).
- **Movies:** MPEG-1 attract/versus streams; Tiny3D opening logos ([media.md](media.md#cartridge-media)).

<a name="n64-07"></a>

## N64-07 · Performance checks

Match arena, fighters, inputs, and camera motion. For finishers, measure both cold first-use spike and average rate ([no-mercy-baseline.md](tests/performance/no-mercy-baseline.md)). Report component, Ares, and console numbers separately:
[Frame checks](testing.md#check-frames) · [Speed and size](testing.md#check-speed-and-size) · [Hardware verification](hardware.md#verify-on-physical-n64).
