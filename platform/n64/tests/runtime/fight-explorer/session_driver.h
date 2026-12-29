/* Private ROM capture. Use submit-to-submit timing and dump only between bouts. */
#pragma once
#include <inttypes.h>

static unsigned explore_case_index, explore_hits;
static uint32_t explore_state;
static bool explore_failed;
static uint32_t explore_sound;
static unsigned explore_sounds;

/* A seeded bout must never hand presentation back to the menus. */
void __wrap_ki_n64_frontend_draw(KiN64Frontend *ui, surface_t *fb, bool hash) {
    (void)ui;
    (void)fb;
    (void)hash;
    ki_n64_fatal("Unexpected frontend frame during fight capture");
}

static unsigned explore_fold(unsigned hash, unsigned value) {
    return (hash ^ value) * 16777619u;
}

#if EXPLORE_SCENES
#include "scenes.h"
#endif
#if EXPLORE_SCANOUT
#include "scanout.h"
#endif
#ifdef EXPLORE_CPU_SAMPLE_ID
#include "cpu_samples.h"
#endif
#if EXPLORE_FRAMES
#include "frames.h"
#endif

#if !EXPLORE_FULL_BOUTS
enum { EXPLORE_PEAKS = 8, EXPLORE_NEIGHBORS = 2 };

enum {
    EXPLORE_EARLY,
    EXPLORE_BEGIN,
    EXPLORE_P1,
    EXPLORE_P2,
    EXPLORE_PROJECTILE,
    EXPLORE_END,
    EXPLORE_ACTORS,
    EXPLORE_PARTICLES,
    EXPLORE_AI_STEP,
    EXPLORE_GAME_STEP,
    EXPLORE_AUDIO,
    EXPLORE_SCOPES
};

typedef struct {
    uint32_t interval;
    uint16_t tick;
    uint8_t vi, view;
} ExploreTiming;

#define EXPLORE_FRAME_STATES (EXPLORE_SCENES || (EXPLORE_PROFILE && !EXPLORE_SCRIPTED))

#if EXPLORE_FRAME_STATES
enum {
    EXPLORE_FALL_FRAME = 16,
    EXPLORE_FINISH_FRAME = 32,
    EXPLORE_DANGER_FRAME = 64,
    EXPLORE_TINT_FRAME = 128
};
#endif

typedef struct {
    uint16_t cpu, prepare, acquire, arena_draw, sprites, hud, fighter_io, transient;
    uint16_t scroll, input[2], group[2], pose[2], scale[2], hit, distance;
#if EXPLORE_PROFILE
    uint16_t scopes[EXPLORE_SCOPES];
#endif
    uint8_t action[2], label[2], timer[2], projectile, actors, flags, blood, flash, trail;
} ExploreContext;

typedef struct {
    unsigned center, interval;
    ExploreContext rows[2 * EXPLORE_NEIGHBORS + 1];
} ExplorePeak;

enum { EXPLORE_TIMING_CAPACITY = EXPLORE_TICKS * 2 + 32 };

static ExploreTiming *explore_timing;
static ExploreContext explore_recent[EXPLORE_NEIGHBORS + 1];
static ExplorePeak explore_peaks[EXPLORE_PEAKS];
static unsigned explore_peak_count;
static unsigned explore_count, explore_last_vi;
static uint64_t explore_last_submit;
#if EXPLORE_SCRIPTED
static unsigned explore_breaker_tick, explore_projectile_ticks[2];
static unsigned explore_projectile_slots[2], explore_projectile_spawns[2], explore_initial_gap;
static uint8_t explore_script_marks[EXPLORE_TICKS + 1];

enum { EXPLORE_P1_LAUNCH = 1, EXPLORE_P2_LAUNCH = 2, EXPLORE_HIT = 4 };

static unsigned explore_heavy_thunder_ticks, explore_thunder_ender_ticks, explore_projectile_owners;

enum { EXPLORE_VIEW_MASK = 15, EXPLORE_BREAKER_FRAME = 16, EXPLORE_PROJECTILE_FRAME = 32 };
#if EXPLORE_SCRIPT_COVERAGE
enum { EXPLORE_PROJECTILE_HIT = 8, EXPLORE_JUMP_FRAME = 64, EXPLORE_CAMERA_FRAME = 128 };

static unsigned explore_last_camera;
#endif
#endif
#if EXPLORE_PROFILE
static uint64_t explore_scopes[EXPLORE_SCOPES];

static void explore_clear_scopes(void) {
    memset(explore_scopes, 0, sizeof explore_scopes);
}

uint64_t ki_explore_particles_begin(void) {
    return explore_cases[explore_case_index].detail ? get_ticks() : 0;
}

void ki_explore_particles_end(uint64_t start) {
    if (start) {
        explore_scopes[EXPLORE_PARTICLES] += get_ticks() - start;
    }
}
#endif

static unsigned explore_input(const ExploreCase *c, unsigned tick, unsigned player) {
#if EXPLORE_SCRIPTED
    (void)c;
    return explore_script[tick][player];
#else
#if EXPLORE_SCENES
    if (!explore_scene()->seeded) {
        return explore_scene_input(tick, player);
    }
#endif
    const KiFighter *f = &game.simulation.fighters[player];
    const KiFighter *opponent = &game.simulation.fighters[1 - player];
    const unsigned forward = f->facing > 0 ? 2 : 1, back = 3 - forward;
    const unsigned phase = tick % 40;
    uint32_t choice = c->seed + (tick / 40 + player * 67) * UINT32_C(0x9e3779b9);
    choice ^= choice >> 16;
    choice *= UINT32_C(0x7feb352d);
    choice ^= choice >> 15;
    const unsigned attack = 16u << (choice % 6);
    const int distance = abs(f->x_q8 - opponent->x_q8) / 256;
    const unsigned style = c->seed % 3;
    if (phase < 12) {
        if (style == 1) {
            return distance < 135 ? back : distance > 220 ? forward : 0;
        }
        if (style == 2 && phase < 5) {
            return forward | 4;
        }
        return distance > 70 ? forward : 0;
    }
    const unsigned move = style == 1 && ((tick / 40) & 1)   ? 0
                          : style == 2 && ((tick / 40) & 1) ? 3
                                                            : (choice >> 5) % 5;
    switch (move) {
    case 0:
        if (phase == 13) {
            return 8;
        }
        if (phase == 14) {
            return 8 | forward;
        }
        if (phase == 15) {
            return forward | attack;
        }
        break;
    case 1:
        if (phase == 13 || phase == 15) {
            return forward;
        }
        if (phase == 16) {
            return forward | attack;
        }
        break;
    case 2:
        if (phase < 16) {
            return back | 8;
        }
        if (phase == 17) {
            return 8 | attack;
        }
        break;
    case 3:
        if (phase < 16) {
            return forward | 4;
        }
        if (phase == 19) {
            return attack;
        }
        break;
    default:
        if (phase == 14 || phase == 21) {
            return attack;
        }
        if (phase >= 28) {
            return back;
        }
        break;
    }
    return 0;
#endif
}
#endif

static void explore_watch_tick(const KiTickInput *input) {
    const KiCombatRuntime *combat = &game.combat;
    const unsigned values[] = {game.simulation.tick,
                               input->held[0],
                               input->held[1],
                               original_cpu.rng_state,
                               combat->hit_event.serial,
                               game.effects.rng,
                               combat->players[0].action,
                               combat->players[1].action,
                               combat->vitals[0].life_q8,
                               combat->vitals[1].life_q8,
                               game.simulation.fighters[0].x_q8,
                               game.simulation.fighters[1].x_q8,
                               game.simulation.fighters[0].elevation_q8,
                               game.simulation.fighters[1].elevation_q8,
                               game.simulation.camera_x_q8,
                               game.simulation.camera_y_q8,
                               combat->announcer.count[0],
                               combat->announcer.count[1]
#if EXPLORE_FULL_BOUTS
                               ,
                               original_cpu.published[0] | (original_cpu.published[1] << 8),
                               original_cpu.published[4] | (original_cpu.published[5] << 8)
#endif
    };
    for (unsigned i = 0; i < sizeof values / sizeof *values; ++i) {
        explore_state = explore_fold(explore_state, values[i]);
    }
#if EXPLORE_SCRIPTED
    const unsigned tick = game.simulation.tick;
    if (explore_hits != combat->hit_event.serial) {
        explore_script_marks[tick] |= EXPLORE_HIT;
#if EXPLORE_SCRIPT_COVERAGE
        /* The one-based slot records the last consumed attack on this tick.
         * Attack owners 0 and 1 are fighters. Later slots are effect actors. */
        const unsigned slot = combat->last_attack_slot;
        if (slot && combat->attacks[slot - 1].owner >= 2) {
            explore_script_marks[tick] |= EXPLORE_PROJECTILE_HIT;
        }
#endif
    }
    if (!explore_breaker_tick && combat->breaker_notice) {
        explore_breaker_tick = game.simulation.tick;
    }
    unsigned projectile_owners = 0, slots[2] = {0, 0};
    for (unsigned i = 2; i < sizeof game.effects.actors / sizeof game.effects.actors[0]; ++i) {
        const KiEffect *effect = &game.effects.actors[i];
        if (!effect->frame || effect->type != 18 || effect->owner >= 2 ||
            (effect->character == KI_CHARACTER_SABREWULF && effect->kind == 20)) {
            continue;
        }
        projectile_owners |= 1u << effect->owner;
        slots[effect->owner] |= 1u << i;
    }
    for (unsigned p = 0; p < 2; ++p) {
        explore_projectile_ticks[p] += (projectile_owners >> p) & 1;
        unsigned launched = slots[p] & ~explore_projectile_slots[p];
        if (launched) {
            explore_projectile_spawns[p] += __builtin_popcount(launched);
            explore_script_marks[tick] |= p ? EXPLORE_P2_LAUNCH : EXPLORE_P1_LAUNCH;
        }
        explore_projectile_slots[p] = slots[p];
        if (game.simulation.fighters[p].character == KI_CHARACTER_THUNDER &&
            combat->players[p].active) {
            explore_heavy_thunder_ticks += combat->players[p].action == 37;
            explore_thunder_ender_ticks += combat->players[p].action == 58;
        }
    }
    explore_projectile_owners = projectile_owners;
#endif
#if EXPLORE_SCENES
    explore_scene_watch();
#endif
    explore_hits = combat->hit_event.serial;
    if (combat->players[0].error || combat->players[1].error || game.effects.errors) {
        explore_failed = true;
    }
}

#if EXPLORE_FULL_BOUTS
#include "full-bout-explorer.h"
#else
static uint16_t explore_u16(unsigned value) {
    return value > UINT16_MAX ? UINT16_MAX : value;
}

__attribute__((unused)) static void explore_frame(uint64_t now, unsigned vi, unsigned cpu,
                                                  unsigned prepare, unsigned acquire, unsigned draw,
                                                  unsigned sprites, unsigned hud, unsigned scroll) {
    unsigned tick = game.simulation.tick;
    uint64_t prior = explore_last_submit;
    unsigned vi_delta = vi - explore_last_vi;
    explore_last_submit = now;
    explore_last_vi = vi;
#if EXPLORE_SCRIPT_COVERAGE
    /* Projected arenas report zero scroll. Measure their camera distance
     * in 1/256 world units so rounding at rest does not count as a zoom. */
    const unsigned camera = ki_arena_is_projected(arena)
                                ? (unsigned)game.simulation.projected_motion.camera.value[3] >> 8
                                : scroll;
    const bool camera_moved = camera != explore_last_camera;
    explore_last_camera = camera;
#endif
    if (!prior || tick < EXPLORE_FIRST) {
#if EXPLORE_PROFILE
        explore_clear_scopes();
#endif
        return;
    }
    assertf(explore_count < EXPLORE_TIMING_CAPACITY, "Explorer frame capacity");
    const unsigned index = explore_count++, interval = TIMER_MICROS(now - prior);
    ExploreTiming *timing = &explore_timing[index];
    *timing = (ExploreTiming){interval, tick, vi_delta < 255 ? vi_delta : 255, 0};
#if EXPLORE_FRAME_STATES
    const KiFinishingState *finishing = &game.combat.finishing;
    if (game.simulation.stage_fall_ticks || finishing->scene.phase) {
        timing->view |= EXPLORE_FALL_FRAME;
    }
    if (finishing->type || finishing->result_owner || finishing->tint || finishing->flash_draw) {
        timing->view |= EXPLORE_FINISH_FRAME;
    }
    const unsigned danger = game.combat.announcer.danger_dialog;
    if (danger) {
        unsigned level = danger & 63;
        if (level >= 32) {
            level ^= 63;
        }
        timing->view |= EXPLORE_DANGER_FRAME;
        if (level >= 4) {
            timing->view |= EXPLORE_TINT_FRAME;
        }
    }
#endif
#if EXPLORE_SCRIPTED
    const KiAnnouncerState *announcer = &game.combat.announcer;
    if ((announcer->count[0] == 99 && announcer->timer[0] > 48) ||
        (announcer->count[1] == 99 && announcer->timer[1] > 48)) {
        timing->view |= EXPLORE_BREAKER_FRAME;
    }
    if (explore_projectile_owners) {
        timing->view |= EXPLORE_PROJECTILE_FRAME;
    }
#if EXPLORE_SCRIPT_COVERAGE
    const KiFighter *players = game.simulation.fighters;
    if (players[0].animation == KI_ANIM_JUMP || players[1].animation == KI_ANIM_JUMP) {
        timing->view |= EXPLORE_JUMP_FRAME;
    }
    if (camera_moved) {
        timing->view |= EXPLORE_CAMERA_FRAME;
    }
#endif
#endif
    if (!explore_cases[explore_case_index].detail) {
        return;
    }
    const KiCombatRuntime *combat = &game.combat;
    const KiFighter *fighters = game.simulation.fighters;
    const unsigned distance = abs(fighters[0].x_q8 - fighters[1].x_q8) / 256;
    unsigned spacing = distance <= 80 ? 1 : distance <= 160 ? 2 : 3;
    unsigned air = fighters[0].airborne + fighters[1].airborne;
    timing->view |= spacing + 4 * air;
    ExploreContext *r = &explore_recent[index % (EXPLORE_NEIGHBORS + 1)];
    r->distance = explore_u16(distance);
    r->cpu = explore_u16(cpu);
    r->prepare = explore_u16(prepare);
    r->acquire = explore_u16(acquire);
    r->arena_draw = explore_u16(draw);
    r->sprites = explore_u16(sprites);
    r->hud = explore_u16(hud);
#if EXPLORE_PROFILE
    for (unsigned i = 0; i < EXPLORE_SCOPES; ++i) {
        r->scopes[i] = explore_u16(TIMER_MICROS(explore_scopes[i]));
    }
    explore_clear_scopes();
#endif
    r->fighter_io = explore_u16(ki_fighters_last_transfer_us);
    r->transient = explore_u16(ki_hit_effects_draw_us);
    r->scroll = scroll;
    r->hit = explore_u16(combat->hit_event.serial);
    r->actors = game.effects.active;
    r->flags = game.simulation.shake_active | (!!combat->finishing.flash_draw << 1) |
               (!!combat->finishing.tint << 2);
    r->projectile = r->blood = r->flash = r->trail = 0;
    for (unsigned i = 2; i < 32; ++i) {
        const KiEffect *actor = &game.effects.actors[i];
        if (!actor->frame) {
            continue;
        }
        r->projectile += actor->type == 18;
        r->blood += actor->type == 17;
        r->flash += actor->type == 21;
        r->trail += actor->type == 26;
    }
    for (unsigned p = 0; p < 2; ++p) {
        /* CPU seats report their published original pad word. Scripted seats
         * report the native replay word. The case mask identifies each lane. */
        const unsigned published =
            original_cpu.published[p * 4] | (original_cpu.published[p * 4 + 1] << 8);
        r->input[p] = (game.combat.cpu_mask & (1u << p)) ? published : effective_held[p];
        r->action[p] = combat->players[p].action;
        r->label[p] = combat->announcer.count[p];
        r->timer[p] = combat->announcer.timer[p];
        r->group[p] = ki_fighter_group(p);
        r->pose[p] = ki_fighter_frame(p);
        r->scale[p] = game.simulation.fighters[p].projection_scale;
    }
    for (unsigned j = 0; j < explore_peak_count; ++j) {
        ExplorePeak *peak = &explore_peaks[j];
        const unsigned offset = index - peak->center;
        if (offset <= EXPLORE_NEIGHBORS) {
            peak->rows[EXPLORE_NEIGHBORS + offset] = *r;
        }
    }
    unsigned slot = explore_peak_count;
    if (slot < EXPLORE_PEAKS) {
        ++explore_peak_count;
    } else {
        slot = 0;
        for (unsigned j = 1; j < EXPLORE_PEAKS; ++j) {
            if (explore_peaks[j].interval < explore_peaks[slot].interval) {
                slot = j;
            }
        }
        if (interval <= explore_peaks[slot].interval) {
            return;
        }
    }
    ExplorePeak *peak = &explore_peaks[slot];
    peak->center = index;
    peak->interval = interval;
    for (unsigned j = 0; j <= EXPLORE_NEIGHBORS && j <= index; ++j) {
        peak->rows[EXPLORE_NEIGHBORS - j] = explore_recent[(index - j) % (EXPLORE_NEIGHBORS + 1)];
    }
}

static void explore_print(void) {
    const ExploreCase *c = &explore_cases[explore_case_index];
    debugf("EXPLORE_CASE case=%u stage=%u p1=%u p2=%u seed=%u mode=%u mask=%u tick=%u frames=%u "
           "state=%08" PRIx32 " sound=%08" PRIx32 " events=%u hits=%u failed=%u\n",
           explore_case_index, c->stage, c->p1, c->p2, c->seed, c->detail, game.combat.cpu_mask,
           (unsigned)game.simulation.tick, explore_count, explore_state, explore_sound,
           explore_sounds, explore_hits, explore_failed);
#if EXPLORE_SCRIPTED
    debugf("EXPLORE_SCRIPT_EVENTS breaker_tick=%u p1_projectile_ticks=%u p2_projectile_ticks=%u "
           "thunder_hk_ticks=%u thunder_ender_ticks=%u p1_projectile_spawns=%u "
           "p2_projectile_spawns=%u hits=%u initial_gap_q8=%u\n",
           explore_breaker_tick, explore_projectile_ticks[0], explore_projectile_ticks[1],
           explore_heavy_thunder_ticks, explore_thunder_ender_ticks, explore_projectile_spawns[0],
           explore_projectile_spawns[1], explore_hits, explore_initial_gap);
    for (unsigned tick = 1; tick <= EXPLORE_TICKS; ++tick) {
        const unsigned marks = explore_script_marks[tick];
        if (marks) {
#if EXPLORE_SCRIPT_COVERAGE
            debugf(
                "EXPLORE_SCRIPT_MARK tick=%u p1_launch=%u p2_launch=%u hit=%u projectile_hit=%u\n",
                tick, !!(marks & EXPLORE_P1_LAUNCH), !!(marks & EXPLORE_P2_LAUNCH),
                !!(marks & EXPLORE_HIT), !!(marks & EXPLORE_PROJECTILE_HIT));
#else
            debugf("EXPLORE_SCRIPT_MARK tick=%u p1_launch=%u p2_launch=%u hit=%u\n", tick,
                   !!(marks & EXPLORE_P1_LAUNCH), !!(marks & EXPLORE_P2_LAUNCH),
                   !!(marks & EXPLORE_HIT));
#endif
        }
    }
#endif
#if EXPLORE_SCENES
    explore_scene_print();
#endif
    for (unsigned i = 0; i < explore_count; ++i) {
        const ExploreTiming *timing = &explore_timing[i];
#if EXPLORE_SCRIPT_COVERAGE
        debugf("EXPLORE_TIME f=%u tick=%u vi=%u us=%" PRIu32
               " view=%u events=%u jump=%u camera=%u\n",
               i, timing->tick, timing->vi, timing->interval, timing->view & EXPLORE_VIEW_MASK,
               (timing->view & (EXPLORE_BREAKER_FRAME | EXPLORE_PROJECTILE_FRAME)) >> 4,
               !!(timing->view & EXPLORE_JUMP_FRAME), !!(timing->view & EXPLORE_CAMERA_FRAME));
#elif EXPLORE_SCRIPTED
        debugf("EXPLORE_TIME f=%u tick=%u vi=%u us=%" PRIu32 " view=%u events=%u\n", i,
               timing->tick, timing->vi, timing->interval, timing->view & EXPLORE_VIEW_MASK,
               timing->view >> 4);
#elif EXPLORE_FRAME_STATES
        debugf("EXPLORE_TIME f=%u tick=%u vi=%u us=%" PRIu32
               " view=%u danger=%u tint=%u fall=%u finish=%u\n",
               i, timing->tick, timing->vi, timing->interval,
               timing->view & ~(EXPLORE_FALL_FRAME | EXPLORE_FINISH_FRAME | EXPLORE_DANGER_FRAME |
                                EXPLORE_TINT_FRAME),
               !!(timing->view & EXPLORE_DANGER_FRAME), !!(timing->view & EXPLORE_TINT_FRAME),
               !!(timing->view & EXPLORE_FALL_FRAME), !!(timing->view & EXPLORE_FINISH_FRAME));
#else
        debugf("EXPLORE_TIME f=%u tick=%u vi=%u us=%" PRIu32 " view=%u\n", i, timing->tick,
               timing->vi, timing->interval, timing->view);
#endif
        for (unsigned j = 0; j < explore_peak_count; ++j) {
            const ExplorePeak *peak = &explore_peaks[j];
            const unsigned offset = i + EXPLORE_NEIGHBORS - peak->center;
            if (offset > 2 * EXPLORE_NEIGHBORS) {
                continue;
            }
            const ExploreContext *r = &peak->rows[offset];
            debugf("EXPLORE_CONTEXT f=%u cpu=%u prepare=%u acquire=%u draw=%u sprite=%u hud=%u "
                   "io=%u transient=%u scroll=%u hit=%u proj=%u actors=%u blood=%u flash=%u "
                   "trail=%u flags=%u distance=%u input=%u/%u action=%u/%u label=%u/%u/%u/%u "
                   "body=%u/%u/%u/%u scale=%u/%u\n",
                   i, r->cpu, r->prepare, r->acquire, r->arena_draw, r->sprites, r->hud,
                   r->fighter_io, r->transient, r->scroll, r->hit, r->projectile, r->actors,
                   r->blood, r->flash, r->trail, r->flags, r->distance, r->input[0], r->input[1],
                   r->action[0], r->action[1], r->label[0], r->label[1], r->timer[0], r->timer[1],
                   r->group[0], r->pose[0], r->group[1], r->pose[1], r->scale[0], r->scale[1]);
#if EXPLORE_PROFILE
            debugf("EXPLORE_SCOPES f=%u early=%u begin=%u p1=%u p2=%u projectile=%u end=%u "
                   "actors=%u particles=%u ai_step=%u game_step=%u audio=%u\n",
                   i, r->scopes[EXPLORE_EARLY], r->scopes[EXPLORE_BEGIN], r->scopes[EXPLORE_P1],
                   r->scopes[EXPLORE_P2], r->scopes[EXPLORE_PROJECTILE], r->scopes[EXPLORE_END],
                   r->scopes[EXPLORE_ACTORS], r->scopes[EXPLORE_PARTICLES],
                   r->scopes[EXPLORE_AI_STEP], r->scopes[EXPLORE_GAME_STEP],
                   r->scopes[EXPLORE_AUDIO]);
#endif
            break;
        }
    }
#if EXPLORE_SCANOUT
    explore_scan_report();
#endif
    debugf("EXPLORE_END case=%u frames=%u\n", explore_case_index, explore_count);
}
#endif

static void explore_reset(KiN64ArenaRenderer *stage, bool *stage_loaded) {
#ifdef EXPLORE_CPU_SAMPLE_ID
    explore_cpu_reset();
#endif
#if EXPLORE_SCANOUT
    explore_scan_reset();
#endif
    const ExploreCase *c = &explore_cases[explore_case_index];
    arena = manual_arena = c->stage;
    characters[0] = c->p1;
    characters[1] = c->p2;
    ki_n64_frontend_stop(&frontend);
    if (*stage_loaded) {
        ki_n64_arena_close(stage);
    }
    ki_n64_frontend_start(&frontend, characters);
    frontend.session.characters[1] = c->p2;
    ki_n64_frontend_capture_palettes(&frontend);
    ki_n64_frontend_stop(&frontend);
#if EXPLORE_FULL_BOUTS
    /* Reserve before arena overlays fragment the free heap. */
    assertf(perf_capture || perf_toggle(true), "Full bout performance capture allocation failed");
#endif
    load_reserved_stage(stage, arena);
    *stage_loaded = true;
#if EXPLORE_SCENES
    const unsigned mask = explore_scene()->cpu_mask;
#else
    const unsigned mask =
        !EXPLORE_SCRIPTED && ki_arcade_ai_stage_supported(arena) ? (EXPLORE_DUEL ? 3 : 2) : 0;
#endif
    ki_n64_arena_reset(stage, &game, c->p1, c->p2, mask);
    ki_session_init(&frontend.session, c->p1, c->p2);
    frontend.session.characters[1] = c->p2;
    frontend.session.phase = EXPLORE_FULL_BOUTS ? KI_SESSION_READY : KI_SESSION_FIGHT;
    frontend.session.mode = KI_SESSION_VERSUS;
    frontend.session.arena = arena;
    frontend.session.records = &frontend.records;
    for (unsigned p = 0; p < 2; ++p) {
        frontend.session.palettes[p] = frontend.palette_ids[p];
    }
    frontend.active = true;
    ki_n64_frontend_apply_palettes(&frontend, &game);
    ki_n64_chicago_rooftop_inputs_changed(stage);
    ki_arcade_ai_new_run(&original_cpu, stderr);
    cpu_difficulty = (KiCpuAiDifficultyState){0};
    begin_original_cpu(mask == 3, 0);
#if EXPLORE_FULL_BOUTS
    assertf(mask == 3, "Full bout requires two recovered CPUs");
    original_cpu.rng_state = c->seed;
    frontend.session.bout = explore_case_index;
#else
    explore_peak_count = explore_count = explore_last_vi = 0;
    explore_last_submit = 0;
#if EXPLORE_PROFILE
    explore_clear_scopes();
#endif
#endif
    ki_n64_audio_reset(ki_n64_arena_spec(arena)->music);
    explore_hits = explore_sounds = 0;
    explore_state = explore_sound = 2166136261u;
    explore_failed = false;
#if EXPLORE_SCRIPTED
    memset(explore_script_marks, 0, sizeof explore_script_marks);
    memset(explore_projectile_slots, 0, sizeof explore_projectile_slots);
    memset(explore_projectile_spawns, 0, sizeof explore_projectile_spawns);
    explore_initial_gap = abs(game.simulation.fighters[0].x_q8 - game.simulation.fighters[1].x_q8);
    explore_breaker_tick = explore_projectile_ticks[0] = explore_projectile_ticks[1] = 0;
    explore_heavy_thunder_ticks = explore_thunder_ender_ticks = explore_projectile_owners = 0;
#endif
    effective_held[0] = effective_held[1] = 0;
#if EXPLORE_SCENES
    explore_scene_place();
#endif
}

static void explore_sound_event(const KiSoundEvent *event) {
#if EXPLORE_SCENES
    explore_scene_sound(event);
#endif
    explore_sound = (explore_sound ^ event->value) * 16777619u;
    explore_sound = (explore_sound ^ event->source) * 16777619u;
    explore_sound = (explore_sound ^ event->tick) * 16777619u;
    explore_sound = (explore_sound ^ (event->character | event->side << 8 | event->direct << 16 |
                                      (uint32_t)event->suppression << 24)) *
                    16777619u;
    ++explore_sounds;
}

static void explore_start(KiN64ArenaRenderer *stage, bool *stage_loaded, bool usb_log) {
#if !EXPLORE_FULL_BOUTS && !EXPLORE_FRAMES
    /* The timing buffer is unused during the game's boot allocations. */
    explore_timing = malloc(EXPLORE_TIMING_CAPACITY * sizeof *explore_timing);
    if (!explore_timing) {
        ki_n64_fatal("Cannot allocate explorer timing buffer");
    }
#endif
    if (usb_log) {
        uint64_t deadline = get_ticks() + 8u * TICKS_PER_SECOND;
        while (get_ticks() < deadline) {
            ki_n64_sc64_reload_poll();
        }
    }
#ifdef EXPLORE_CPU_SAMPLE_ID
    debugf("EXPLORE_CPU_ID id=%s period_us=%u\n", EXPLORE_CPU_SAMPLE_ID, EXPLORE_CPU_PERIOD_US);
#endif
#if EXPLORE_SCENES
    explore_scene_load_report(stage, stage_loaded);
#endif
#if EXPLORE_FRAMES
    explore_frames_start();
#endif
    explore_reset(stage, stage_loaded);
}

static unsigned explore_ticks(void) {
#if EXPLORE_SCENES
    return explore_scene()->ticks;
#else
    return EXPLORE_TICKS;
#endif
}

static bool explore_bout_over(void) {
#if EXPLORE_FULL_BOUTS
    return explore_failed || frontend.session.phase == KI_SESSION_RESULT;
#else
    return game.simulation.tick >= explore_ticks() || explore_failed ||
           frontend.session.phase != KI_SESSION_FIGHT;
#endif
}

static bool explore_between_bouts(KiN64ArenaRenderer *stage, bool *stage_loaded, unsigned frame,
                                  KiSessionClocks clocks) {
    if (explore_case_index == sizeof explore_cases / sizeof *explore_cases) {
        ki_n64_audio_pump();
        return true;
    }
    if (explore_bout_over()) {
#ifdef EXPLORE_CPU_SAMPLE_ID
        explore_cpu_report();
#endif
#if EXPLORE_SCANOUT
        scan_active = false;
#endif
#if EXPLORE_FULL_BOUTS
        explore_full_finish(frame);
#else
        ki_n64_audio_report(frame, (unsigned)game.simulation.tick);
        explore_print();
#endif
        ++explore_case_index;
        if (explore_case_index == sizeof explore_cases / sizeof *explore_cases) {
#if !EXPLORE_FULL_BOUTS && !EXPLORE_FRAMES
            free(explore_timing);
            explore_timing = NULL;
#endif
            debugf("EXPLORE_DONE cases=%u\n", explore_case_index);
            return true;
        }
        explore_reset(stage, stage_loaded);
        *clocks.audio_tick = *clocks.vi = 0;
        *clocks.previous = *clocks.frame_start = get_ticks();
        *clocks.accumulator = 0;
        ki_io_pause_ticks = 0;
    }
#if EXPLORE_FRAMES
    explore_frames_pace(clocks);
#endif
#ifdef EXPLORE_CPU_SAMPLE_ID
    explore_cpu_update();
#endif
    quiet_usb_log = true;
    return false;
}

#if !EXPLORE_FULL_BOUTS
static bool explore_tick_input(KiTickInput *record) {
    if (game.simulation.tick >= explore_ticks()) {
        return false;
    }
#if EXPLORE_FRAMES
    if (!explore_frames_tick()) {
        return false;
    }
#endif
    const ExploreCase *c = &explore_cases[explore_case_index];
    for (unsigned p = 0; p < 2; ++p) {
        record->held[p] =
            (game.combat.cpu_mask & (1u << p)) ? 0 : explore_input(c, game.simulation.tick, p);
        record->pressed[p] = 0;
    }
    return true;
}
#endif

static bool explore_cpu_stopped(const KiArcadeAi *cpu) {
    quiet_usb_log = false;
    debugf("EXPLORE_CPU_STOP case=%u tick=%u reason=%s pc=%08lx read=%08lx\n", explore_case_index,
           (unsigned)game.simulation.tick, cpu->stop_reason ? cpu->stop_reason : "unknown",
           (unsigned long)cpu->source_pc, (unsigned long)cpu->read_address);
    explore_failed = true;
    return true;
}

static bool explore_tick_done(bool advance, const KiTickInput *record) {
    if (advance) {
#ifdef EXPLORE_CPU_SAMPLE_ID
        explore_cpu_update();
#endif
        explore_watch_tick(record);
    }
    return explore_failed || (EXPLORE_FULL_BOUTS && frontend.session.phase == KI_SESSION_RESULT);
}

static bool explore_skip_frame(void) {
    return explore_failed || (EXPLORE_FULL_BOUTS ? frontend.session.phase == KI_SESSION_RESULT
                                                 : frontend.session.phase != KI_SESSION_FIGHT);
}

#if EXPLORE_PROFILE
/* Linked with --wrap for each name. */
#define EXPLORE_WRAP(result, name, params, call, scope, declare, finish)                           \
    result __real_##name params;                                                                   \
    result __wrap_##name params {                                                                  \
        const bool detailed = explore_case_index < sizeof explore_cases / sizeof *explore_cases && \
                              explore_cases[explore_case_index].detail;                            \
        uint64_t start = detailed ? get_ticks() : 0;                                               \
        declare __real_##name call;                                                                \
        if (start)                                                                                 \
            explore_scopes[scope] += get_ticks() - start;                                          \
        finish                                                                                     \
    }
#define EXPLORE_WRAP_VOID(name, params, call, scope)                                               \
    EXPLORE_WRAP(void, name, params, call, scope, , )
#define EXPLORE_WRAP_BOOL(name, params, call, scope)                                               \
    EXPLORE_WRAP(bool, name, params, call, scope, bool success =, return success;)
EXPLORE_WRAP_VOID(ki_fighters_prepare_early, (surface_t * surface, const KiGame *state),
                  (surface, state), EXPLORE_EARLY)
EXPLORE_WRAP_VOID(ki_fighters_draw_begin, (surface_t * surface, const KiSimulation *sim),
                  (surface, sim), EXPLORE_BEGIN)
EXPLORE_WRAP_VOID(ki_fighters_draw_player,
                  (surface_t * surface, const KiSimulation *sim, unsigned p), (surface, sim, p),
                  EXPLORE_P1 + p)
EXPLORE_WRAP_VOID(ki_fighters_draw_projectile, (surface_t * surface, const KiEffect *effect),
                  (surface, effect), EXPLORE_PROJECTILE)
EXPLORE_WRAP_VOID(ki_fighters_draw_end, (surface_t * surface), (surface), EXPLORE_END)
EXPLORE_WRAP_VOID(ki_hit_effects_draw_state,
                  (surface_t * surface, const KiSimulation *sim, const KiEffectsState *state),
                  (surface, sim, state), EXPLORE_ACTORS)
/* Some arenas defer audio until rendering, so this total can overlap the arena draw. */
EXPLORE_WRAP_VOID(ki_n64_audio_tick, (void), (), EXPLORE_AUDIO)
EXPLORE_WRAP_VOID(ki_n64_audio_tick_flat, (void), (), EXPLORE_AUDIO)
EXPLORE_WRAP_VOID(ki_n64_audio_tick_coliseum, (void), (), EXPLORE_AUDIO)
EXPLORE_WRAP_VOID(ki_n64_audio_pump, (void), (), EXPLORE_AUDIO)
/* The recovered AI adapter calls the native game step. Keep both inclusive
 * timings so a caller can separate the adapter from the game step. */
EXPLORE_WRAP_BOOL(ki_arcade_ai_step,
                  (KiArcadeAi * ai, KiGame *state, const uint8_t *bank, const KiTickInput *pad,
                   KiSoundSink sound, void *ctx),
                  (ai, state, bank, pad, sound, ctx), EXPLORE_AI_STEP)
EXPLORE_WRAP_BOOL(ki_game_step_raw,
                  (KiGame * state, const uint8_t *bank, uint32_t tick, const uint8_t pad[14],
                   const int idle[2], KiParticleRandom random, void *rng, KiSoundSink sound,
                   void *ctx),
                  (state, bank, tick, pad, idle, random, rng, sound, ctx), EXPLORE_GAME_STEP)
EXPLORE_WRAP_BOOL(ki_game_step_sound,
                  (KiGame * state, const uint8_t *bank, const KiTickInput *pad, const int idle[2],
                   KiParticleRandom random, void *rng, KiSoundSink sound, void *ctx),
                  (state, bank, pad, idle, random, rng, sound, ctx), EXPLORE_GAME_STEP)
#endif
