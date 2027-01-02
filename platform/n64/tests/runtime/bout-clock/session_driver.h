#pragma once
#include "platform/n64/src/render/hud/hud_batch.h"
#include "fighter_workspace.h"
#include "ready_hud.h"
#ifdef KI_CANYON_COLD_CONFIRM
#include "portrait_index.h"
#include "cold_selection.h"
#endif
#include "platform/n64/src/io/clock_window.h"
#include "platform/n64/src/render/display/pitched_copy.h"

_Static_assert(sizeof(KiBoutScratch) <= KI_N64_CLOCK_SCRATCH_BYTES, "clock lease too small");

static KiBoutClock castle_live;
static KiCastleBanks castle_banks;
static const KiLayeredAsset *bout_layers;

/* The shared provider never retains a frame across reads. Reuse the
 * renderer's current bank and share its decompressed page cache. */
static KiN64ClockWindow castle_window;
static uint64_t castle_read_ticks, castle_step_ticks;
static unsigned castle_reads, castle_attempts;

static const uint8_t *castle_bank_span(void *context, size_t offset, size_t bytes) {
    const KiN64FighterBank *bank = *(const KiN64FighterBank **)context;
    return ki_n64_clock_span(&castle_window, bank, offset, bytes);
}

static const uint8_t *castle_timed_span(void *context, size_t offset, size_t bytes) {
    uint64_t start = get_ticks();
    const uint8_t *span = castle_bank_span(context, offset, bytes);
    castle_read_ticks += get_ticks() - start;
    ++castle_reads;
    return span;
}

static void castle_copy_check(void) {
    enum {
        n = offsetof(KiGame, projected_scene),
        after = n + 1024 + (offsetof(KiGame, projected_flash) - n) % 16,
        bytes = after + sizeof(KiGame) - offsetof(KiGame, projected_flash),
        span = (bytes + 63) & ~15
    };

    uint8_t *base = ki_n64_fighter_clock_acquire(span * 2);
    if (!base) {
        ki_n64_fatal("No copy test workspace");
    }
    for (unsigned i = 0; i < span; i++) {
        base[i] = (uint8_t)(i * 73 + (i >> 8));
    }
    for (unsigned offset = 0; offset <= 8; offset += 8) {
        uint8_t *src = base + 16 + (8 - offset);
        uint8_t *dst = base + span + 16 + offset;
        memset(base + span, 0x5a, span);
        if (!ki_n64_copy_state(dst, src, n, after, bytes) || memcmp(dst, src, n) != 0 ||
            memcmp(dst + after, src + after, bytes - after) != 0 || dst[-1] != 0x5a ||
            dst[bytes] != 0x5a || ki_n64_copy_state(dst, src + 1, n, after, bytes) ||
            ki_n64_copy_state(src + 8, src, n, after, bytes)) {
            ki_n64_fatal("Clock copy mismatch");
        }
        for (unsigned i = n; i < after; ++i) {
            if (dst[i] != 0x5a) {
                ki_n64_fatal("Clock copy touched inactive scene");
            }
        }
    }
    ki_n64_fighter_clock_release();
    debugf("CASTLE_COPY bytes=%u aligned=2 rejected=4 gap=%u\n", (unsigned)(n + bytes - after),
           (unsigned)(after - n));
}

static void castle_pose_check(void) {
    unsigned got = 0;
    if (ki_n64_fighter_clock_frame(0, characters[0], 0, 1, &got)) {
        ki_n64_fatal("Pose borrow outside clock lease");
    }
    uint8_t *data = ki_n64_fighter_clock_acquire(KI_N64_CLOCK_SCRATCH_BYTES);
    unsigned checked = 0;
    for (unsigned i = 0; i < 2; ++i) {
        const KiFighterGroup *group = ki_fighter_body_group(characters[i], 0);
        if (!data || group->bytes > KI_N64_CLOCK_SCRATCH_BYTES ||
            !ki_n64_fighter_bank_read(ki_n64_fighter_bank(false), group->offset, data,
                                      group->bytes)) {
            ki_n64_fatal("Clock pose reference unavailable");
        }
        for (unsigned frame = 1; frame <= group->frames; ++frame) {
            unsigned off = ki_fighter_frame_word(data + 4 + 4 * frame);
            const uint8_t *pose = ki_n64_fighter_clock_frame(i, characters[i], 0, frame, &got);
            if (off == group->bytes && !pose) {
                continue;
            }
            if (!pose || off >= group->bytes ||
                got != ki_fighter_frame_bytes(data, group->frames, off) ||
                memcmp(pose, data + off, got)) {
                ki_n64_fatal("Clock pose mismatch");
            }
            ++checked;
        }
    }
    ki_n64_fighter_clock_release();
    debugf("CASTLE_POSE checked=%u\n", checked);
}

static void castle_start(KiN64ArenaRenderer *stage, bool *stage_loaded, bool clocked, bool trace) {
    arena = manual_arena = BOUT_CANYON ? KI1_STAGE_CANYON : KI1_STAGE_CASTLE_INTERIOR;
    characters[0] = KI_CHARACTER_COMBO;
    characters[1] = BOUT_CANYON ? KI_CHARACTER_THUNDER : KI_CHARACTER_SABREWULF;
    ki_n64_frontend_stop(&frontend);
    if (*stage_loaded) {
        ki_n64_arena_close(stage);
    }
    if (trace) {
        check_ready_hud();
    }
    ki_n64_frontend_start(&frontend, characters);
#ifdef KI_CANYON_COLD_CONFIRM
    KiCastleSelection initial;
    unsigned prompt, epoch = ki_cold_count_epoch();
    uint64_t before = get_ticks();
    if (!cold_selection(&initial, &prompt)) {
        ki_n64_fatal("Cannot derive cabinet selection");
    }
    debugf("COLD now=%lx timer=%lx tick=%u cylinder=%u epoch=%x prompt=%u us=%u\n",
           (unsigned long)initial.now, (unsigned long)initial.timer, initial.tick,
           initial.cylinder, epoch, prompt, (unsigned)TIMER_MICROS(get_ticks() - before));
#endif
    frontend.session.characters[1] = characters[1];
    ki_n64_frontend_capture_palettes(&frontend);
    ki_n64_frontend_stop(&frontend);
    load_reserved_stage(stage, arena);
    *stage_loaded = true;
    reset_arena_fight(stage, 2);
    ki_session_init_arcade(&frontend.session, characters[0]);
    frontend.session.characters[1] = characters[1];
    frontend.session.phase = KI_SESSION_READY;
    frontend.session.arena = arena;
    frontend.session.cabinet = true;
    frontend.active = true;
    ki_n64_frontend_apply_palettes(&frontend, &game);
    ki_n64_chicago_rooftop_inputs_changed(stage);

#ifndef KI_CANYON_COLD_CONFIRM
    /* Same external direct-selection phase as the Castle desktop control.
     * No CPU decisions, frame times or RNG outputs are supplied. */
#ifdef KI_CANYON_SELECTION
    KiCastleSelection initial = KI_CANYON_SELECTION;
    const unsigned epoch = KI_CANYON_EPOCH, prompt = KI_CANYON_PROMPT;
#else
    KiCastleSelection initial = {0x757268c0, 0x756be104, 10, 343};
    const unsigned epoch = 0x22a9, prompt = 17;
#endif
#endif
    KiArcadeAiFrame phase;
    uint32_t seed;
    if (!ki_direct_select(initial, epoch, arena, ki_character_original(characters[1]) - 1, &phase,
                          &seed)) {
        ki_n64_fatal("Cannot derive Castle opening");
    }
    ki_arcade_ai_new_seeded_run(&original_cpu, seed, stderr);
    cpu_difficulty = (KiCpuAiDifficultyState){0};
    begin_original_cpu(false, 0);
    if (clocked) {
        int bytes = 0;
        const uint8_t *hud = ki_n64_asset_load("/hud.bin", &bytes);
        castle_window = (KiN64ClockWindow){.data = malloc(KI_N64_CLOCK_WINDOW_BYTES)};
        static const KiN64FighterBank *body, *glow;
        body = ki_n64_fighter_bank(false);
        glow = ki_n64_fighter_bank(true);

        /* The body cache is only used on flat stages. The layered
         * index has the same lifetime and is rebuilt on every mount. */
        static union {
            KiClockBodyCache bodies;
#if defined(KI_CANYON_SELECTION) || defined(KI_CANYON_COLD_CONFIRM)
            KiLayerClockCache layers;
#endif
        } cache;

        castle_banks =
            (KiCastleBanks){.body_frame = ki_n64_fighter_clock_frame,
                            .stream = {.size = body->raw_bytes,
                                       .read = trace ? castle_timed_span : castle_bank_span,
                                       .context = &body},
                            .glow = {.size = glow->raw_bytes,
                                     .read = trace ? castle_timed_span : castle_bank_span,
                                     .context = &glow},
                            .effects = {.data = ki_hit_effects_bank(), .size = KI_FX_BYTES},
                            .combo = {.data = ki_n64_hud_combo_bank(), .size = KI_COMBO_BYTES},
                            .hud = {.data = hud, .size = bytes},
                            .initial_prompt = prompt,
                            .freeplay = BOUT_CANYON};
        if (BOUT_CANYON) {
            bout_layers = &stage->coliseum.asset;
#if defined(KI_CANYON_SELECTION) || defined(KI_CANYON_COLD_CONFIRM)
            static const uint16_t runs[] = KI_CANYON_CLOCK_RUNS;
            if (!ki_layer_clock_index(&cache.layers, bout_layers, runs,
                                      sizeof runs / sizeof runs[0])) {
                ki_n64_fatal("Cannot index Canyon scenery");
            }
            castle_banks.layers = &cache.layers;
#endif
        } else {
            castle_banks.castle_runs = ki_castle_runs;
            cache.bodies = (KiClockBodyCache){0};
            castle_banks.body_cache = &cache.bodies;
            const KiStage *flat = &stage->flat;
            const uint32_t *head = (const uint32_t *)flat->cache;
            if (!head || flat->cache_bytes < 48 || head[10] > (unsigned)flat->cache_bytes ||
                head[11] != 99 || head[11] > ((unsigned)flat->cache_bytes - head[10]) / 1200) {
                ki_n64_fatal("Missing Castle motion");
            }
            castle_banks.motion = flat->cache + head[10];
            castle_banks.motion_count = head[11];
            castle_banks.motion_stage = arena;
        }
        if (!castle_window.data || !hud || bytes != KI_HUD_BYTES ||
            !ki_bout_clock_start(&castle_live, &game, &phase, NULL)) {
            ki_n64_fatal("Cannot start Castle clock");
        }
        if (trace) {
            castle_copy_check();
            castle_pose_check();
        }
    }
    ki_n64_audio_reset(ki_n64_arena_spec(arena)->music);
    debugf("CASTLE_START seed=%lx level=%u scratch=%u\n", (unsigned long)seed,
           cpu_difficulty.effective_level, (unsigned)sizeof(KiBoutScratch));
}

static void castle_input(KiTickInput *record) {
    unsigned t = record->tick;
    *record = (KiTickInput){.tick = t,
                            .held = {!BOUT_CANYON && t >= 19 && t < 99 ? 2 : 0},
                            .pressed = {!BOUT_CANYON && t == 19 ? 2 : 0}};
}

static bool castle_update(KiTickInput *record, bool trace) {
    unsigned t = record->tick;
    KiBoutScratch *scratch = ki_n64_fighter_clock_acquire(sizeof *scratch);
    if (!scratch) {
        ki_n64_fatal("Clock workspace busy");
    }
    unsigned frame = castle_live.time.phase.frame;
    uint64_t start = trace ? get_ticks() : 0;
    castle_banks.observation = ki_n64_clock_temporary(&castle_window, sizeof(KiClockCost));
    bool ok = ki_bout_clock_step(&castle_live, scratch, &original_cpu, &game, record, &castle_banks,
                                 bout_layers, NULL, cpu_audio_event, NULL);
    if (!trace) {
        ki_n64_fighter_clock_release();
        return ok;
    }
    castle_step_ticks += get_ticks() - start;
    if (ok) {
        KiArcadeAiTrial *trial = &scratch->flat.update;
        if (t >= 80) {
            castle_attempts += trial->attempts;
        }
        debugf("BOUT %u %x %x %x %x %x %lx ", t, frame,
               t < 80 ? 0 : (unsigned)trial->engine.entry_cycles,
               t < 80 ? 0 : (unsigned)trial->engine.return_cycles,
               t < 80 ? (unsigned)scratch->flat.ready_gate : (unsigned)trial->next.gate_before,
               t < 80 ? 0 : (unsigned)trial->next.gate_after,
               (unsigned long)original_cpu.rng_state);
        for (unsigned i = 0; i < 8; i++) {
            debugf("%02x", original_cpu.published[i]);
        }
        debugf(" %x\n", original_cpu.queued_BF);
    } else {
        debugf("BOUT_STOP %u\n", t);
    }
    ki_n64_fighter_clock_release();
    if (ok && (t == 79 || t == BOUT_TICKS - 1)) {
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        debugf("CASTLE_COST end=%u heap_free=%d step_us=%u reads=%u read_us=%u attempts=%u\n", t,
               heap.free, (unsigned)TIMER_MICROS(castle_step_ticks), castle_reads,
               (unsigned)TIMER_MICROS(castle_read_ticks), castle_attempts);
        castle_read_ticks = castle_step_ticks = castle_reads = castle_attempts = 0;
    }
    return ok;
}
