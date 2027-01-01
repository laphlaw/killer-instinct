/* Game ticks, resets for each stage, the match clock, and the callbacks that
 * connect combat, effects, animation and sound for one tick. */

#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <assert.h>
#include <string.h>
#include "core/game/game_policy.h"

typedef struct {
    KiGame *game;
    const uint8_t *bank;
    KiParticleRandom particle_random;
    void *random_context;
    KiSoundSink sound;
    void *sound_context;
    KiCombatRawActorHooks *actors;
    int idle_choice[2];
    unsigned clear_idle;
} TickContext;

static void on_hit(void *u, const KiSimulation *s, unsigned a, unsigned v, const uint8_t *r,
                   bool blocked, const KiFighter *source) {
    TickContext *c = u;
    ki_effects_spawn_from(&c->game->effects, c->bank, s, a, v,
                          c->game->combat.vitals[v].chain_hits, r, blocked, source);
}

static bool mirrored_projectiles(const TickContext *c) {
    unsigned stage = c->game->simulation.stage;
    return stage >= KI1_STAGE_CASTLE_ROOFTOP && stage <= KI1_STAGE_SKY_PLATFORM;
}

/* aaa0: the clash sounds come before the shared particle burst; ordinary
 * shots are not filtered by owner. Particle randomness uses the usual
 * particle RNG. */
static void on_projectile_clash(void *u, const KiEffect *a, const KiEffect *b, int32_t x,
                                int32_t z) {
    TickContext *c = u;
    if (c->sound) {
        KiSoundEvent e = {c->game->simulation.tick,
                          0x8800aaa8,
                          508,
                          a->character,
                          a->owner,
                          1,
                          c->game->combat.announcer.suppression};
        c->sound(c->sound_context, &e);
        e.source = 0x8800aab0;
        e.value = 2508;
        c->sound(c->sound_context, &e);
    }
    int sa = a->speed ? a->speed : 0x300, sb = b->speed ? b->speed : 0x300;
    if (c->bank) {
        ki_effects_particle_burst(&c->game->effects, c->bank, x, (a->y + b->y) >> 1, z, sa + sb,
                                  (b->color << 8) | a->color, 0, 0, mirrored_projectiles(c),
                                  c->particle_random, c->random_context);
    }
}

static void projectile_clashes(TickContext *c, unsigned actor) {
    KiEffect *a = &c->game->effects.actors[actor];
    if (a->type != 18 || a->kind == 20 || a->kind == 21 || a->variant == 1 ||
        (a->kind == 11 && a->count)) {
        return;
    }
    bool flying_bat = a->kind == 22;
    for (unsigned i = 2; i < 32; ++i) {
        KiEffect *b = &c->game->effects.actors[i];
        int32_t midpoint[2];
        /* a7c8 skips orbiting and selected bats. A flying bat initiates
         * contact only against another player's flying bat (a814–a83c). */
        if (i == actor || b->type != 18 || b->kind == 20 || b->kind == 21 || b->variant == 1 ||
            (flying_bat && (b->kind != 22 || a->owner == b->owner))) {
            continue;
        }
        if (!ki_effects_projectile_overlap(c->bank, a, b, mirrored_projectiles(c), midpoint)) {
            continue;
        }
        a->flags = b->flags = 64;
        a->count = b->count = 1; /* a8d4-a8e8, including same-owner pairs. */
        if (b->kind == 22) {
            /* a908–a944 uses the bat's return motion and the initiator's
             * impact continuation in place of the ordinary clash burst. */
            b->return_speed = flying_bat ? -0x140 : 0x140;
            a->flags = 0xe0;
            if (flying_bat) {
                a->return_speed = b->return_speed;
                a->vy = -0x280;
                b->vy = 0x280;
                ki_effects_bat_clash(&c->game->effects, c->bank, actor);
            }
        } else {
            on_projectile_clash(c, a, b, midpoint[0], midpoint[1]);
        }
    }
}

static void on_projectile_trail(void *u, const KiEffect *e, int dx, int dz) {
    TickContext *c = u;
    if (c->bank && !(c->actors->frame_clock & 3)) {
        ki_effects_particle_burst(&c->game->effects, c->bank, e->x, e->y, e->z, 0x380,
                                  e->color * 257, dx, dz, mirrored_projectiles(c),
                                  c->particle_random, c->random_context);
    }
}

static void on_projectile_ground_burst(void *u, const KiEffect *e, int dx, int dz) {
    TickContext *c = u;
    if (c->bank) {
        ki_effects_particle_burst(&c->game->effects, c->bank, e->x, e->y + 0x400, e->z,
                                  2 * (uint16_t)e->speed, e->color * 257, dx, dz,
                                  mirrored_projectiles(c), c->particle_random, c->random_context);
    }
}

static void on_projectile(void *u, KiSimulation *s, unsigned actor) {
    TickContext *c = u;
    KiEffect *e = &c->game->effects.actors[actor];
    if (e->type == 30) {
        if (e->variant) {
            unsigned p = e->owner;
            const KiActorCommands *q = &c->game->combat.commands[p];
            const KiCombatState *body = &c->game->combat.players[p];
            e->frame = body->frame;
            e->group = body->group;
            e->facing = s->fighters[p].facing;
            e->glow = body->glow;
            e->render_flags = q->render_flags;
            e->glow_phase = q->glow_phase;
            if (!q->body_clip_mode) {
                memset(e, 0, sizeof(*e));
                return;
            } /* 04FAC->045AC, after pose copy. */
            e->body_clip = (q->body_clip << 16) | (q->body_clip >> 16);
            e->character = s->fighters[p].character;
        }
        return;
    }
    ki_combat_projectile_prepare(&c->game->combat, &c->game->effects, s, actor);
    /* 0464c/047a0/050c4: Sabre's owned bats return through their orbit handler.
     * Like04c98's variant2 clipping path, they bypass the generic04d0c burst. */
    if (e->type == 18 && (e->flags & 64) && e->variant != 2 && e->kind != 20 && e->kind != 21 &&
        e->kind != 22) {
        ki_effects_projectile_impact(&c->game->effects, c->bank, e, mirrored_projectiles(c),
                                     c->particle_random, c->random_context);
    }
    KiCombatHooks hooks = {.context = c,
                           .sound = c->sound,
                           .sound_context = c->sound_context,
                           .effect_bank = c->bank,
                           .raw_actors = c->actors,
                           .projectile_trail =
                               c->actors && c->actors->stamp_actions ? on_projectile_trail : NULL,
                           .projectile_ground_burst = on_projectile_ground_burst};
    ki_combat_projectile_tick(&c->game->combat, &hooks, &c->game->effects, s, actor);
    projectile_clashes(c, actor);
}

/* On N64 uint32_t and unsigned have different function return types. */
static unsigned actor_particle_draw(void *context) {
    const TickContext *c = context;
    return c->actors->actor_random(c->actors->actor_random_context);
}

static bool project_effects_this_tick(const TickContext *c) {
    const KiFinishingState *f = &c->game->combat.finishing;
    /* 0238C/02394 branch to 0702C before 0120C. The actors have
     * moved, but retain their previous screen coordinates and scale.
     * A delayed finisher reloads 195 before the decrement. */
    bool handoff = f->result_owner && !(f->type && f->delay) &&
                   (f->result_ticks == 61 || f->result_ticks == 1);
    return !handoff && (!c->actors || !c->actors->opening.extra);
}

static void on_motion(void *u, KiSimulation *s) {
    TickContext *c = u;
    const KiCombatRawActorHooks *actors = c->actors;
    /* Projectile bursts at 04D0C draw from the same stream as the actors.
     * Scope the callback to projectile handling, including clashes and ground hits. */
    TickContext projectile = *c;
    if (!c->particle_random && actors && actors->stamp_actions && actors->actor_random) {
        projectile.particle_random = actor_particle_draw;
        projectile.random_context = c;
    }
    ki_effects_advance_actors(&c->game->effects, c->bank, s, &projectile, on_projectile, c->sound,
                              c->sound_context, c->game->combat.announcer.suppression,
                              actors ? actors->actor_random : NULL,
                              actors ? actors->actor_random_context : NULL,
                              project_effects_this_tick(c), actors ? actors->work : NULL);
    unsigned counts[2];
    bool hidden[2];
    for (unsigned p = 0; p < 2; ++p) {
        counts[p] = c->game->combat.commands[p].charge_count;
        hidden[p] = c->game->combat.commands[p].resource_hidden != 0;
    }
    ki_effects_resource_tick(&c->game->effects, c->bank, s, counts, hidden);
}

static void on_ambient(void *u, KiSimulation *s, unsigned p) {
    TickContext *c = u;
    const KiCombatRawActorHooks *actors = c->actors;
    bool arcade = actors && actors->stamp_actions;
    unsigned clock = arcade ? actors->frame_clock : s->tick + 222;
    bool shared = arcade && actors->actor_random;
    KiParticleRandom draw = shared ? actor_particle_draw : c->particle_random;
    void *context = shared ? c : c->random_context;
    ki_effects_glacius_tail(&c->game->effects, s, p, clock, draw, context);
    ki_effects_cinder_embers(&c->game->effects, s, p, clock, draw, context);
    KiCombatRuntime *b = &c->game->combat;
    if (c->bank && b->boss_death_ticks && b->boss_death_player == p) {
        for (unsigned i = 0; i < 2; ++i) {
            ki_effects_boss_burst(&c->game->effects, c->bank, s, p, b->boss_death_ticks,
                                  b->boss_death_kind, c->particle_random, c->random_context);
        }
    }
}

static void on_afterimage(void *u, const KiSimulation *s, unsigned p) {
    TickContext *c = u;
    KiEffectsState *pool = &c->game->effects;
    const KiFighter *f = &s->fighters[p];
    KiFighterVisual pose = ki_game_visual(c->game, p);
    KiEffect *e = &pool->actors[ki_effects_allocate(pool)];
    /* Original type31 keeps the copied pose/world position; later updates only
     * change painter order and projection. No ground shadow, glow or stretching. */
    e->type = 31;
    e->owner = p;
    e->character = f->character;
    e->x = f->x_q8;
    e->y = f->elevation_q8;
    e->z = 68608 + f->depth_q8;
    e->group = pose.group;
    e->frame = pose.frame;
    e->facing = f->facing;
    e->timer = 20;
    if (c->game->combat.commands[p].morph_character) {
        e->palette = (c->game->combat.commands[p].body_palette & 127) + 1;
    }
}

static KiWorkingInputGates on_working_gates(void *u, unsigned p) {
    TickContext *c = u;
    KiWorkingInputGates gates = ki_game_working_input_gates(c->game, p);
    if (c->actors && c->actors->working_distance) {
        gates.distance = *c->actors->working_distance;
        gates.present |= 1u << KI_WORKING_GATE_DISTANCE;
    }
    return gates;
}

static void on_order(void *u, unsigned a, unsigned p) {
    TickContext *c = u;
    ki_effects_order(&c->game->effects, a, p);
}

static unsigned on_idle_entry(void *u, unsigned p, const KiFighter *f) {
    TickContext *c = u;
    if (c->clear_idle & (1u << p)) {
        c->game->animation[p].script_active = 0;
        c->clear_idle &= ~(1u << p);
    }
    unsigned entry = ki_animation_idle_entry(&c->game->animation[p], p, f);
    if (entry && c->actors && c->actors->stamp_actions && c->game->combat.base_rate[p]) {
        /* 0670C..06748 restores the pair rate before the idle RNG call.
         * Older sessions without initialized pair rates keep their defaults. */
        uint32_t base = c->game->combat.base_rate[p];
        KiFighter *actor = &c->game->simulation.fighters[p];
        actor->motion_rate = (uint16_t)base;
        actor->script_rate = (uint16_t)(base >> 16);
    }
    if (entry && c->actors && c->actors->actor_random) {
        uint32_t draw = c->actors->actor_random(c->actors->actor_random_context);
        c->idle_choice[p] = (int)ki_animation_idle_variant(f->character, draw);
    }
    return entry;
}

void ki_game_reset(KiGame *g) {
    memset(g, 0, sizeof(*g));
    ki_simulation_reset(&g->simulation);
    ki_combat_reset_state(&g->combat);
    ki_effects_reset(&g->effects);
    g->hud = (KiHudState){.tick = 221, .timer = 98, .timer_fraction = 42, .timer_visible = 1};
    for (unsigned p = 0; p < 2; ++p) {
        ki_animation_reset(&g->animation[p], p);
        g->hud.players[p] = (KiHudPlayer){.life_q8 = 0x7800, .display_q8 = 0x7800, .character = p};
    }
}

KiWorkingInputGates ki_game_working_input_gates(const KiGame *g, unsigned p) {
    assert(g && p < 2);
    const KiCombatRuntime *c = &g->combat;
    const KiFighter *f = &g->simulation.fighters[p];
    KiWorkingInputGates w = {.finishing_type = g->cpu_ai_state.reserved[8],
                             .match_clock = g->match_clock,
                             .finish_committed = (uint8_t)c->finish_committed,
                             .result_ticks = c->finishing.result_ticks,
                             .round_ticks = (uint8_t)c->round_ticks};
    w.present = 1u << KI_WORKING_GATE_FINISHING_TYPE | 1u << KI_WORKING_GATE_MATCH_CLOCK |
                1u << KI_WORKING_GATE_FINISH_COMMITTED | 1u << KI_WORKING_GATE_RESULT_TICKS |
                1u << KI_WORKING_GATE_ROUND_TICKS | 1u << KI_WORKING_GATE_COUNTER_6229;
    w.counter_6229 = c->round_6229;
    /* 06e24 SH7800 / contact stores: raw halfword54. */
    if (c->vitals[p].life_q8 <= 0xffffu) {
        w.life = (uint16_t)c->vitals[p].life_q8;
        w.present |= 1u << KI_WORKING_GATE_LIFE;
    }
    /* E4 writers02dec/031a8/06f18/077bc (+set opcode) all own danger; 031a8's
     * magnitude inherits the live61f4 distance, its nonzero value does not. */
    if (c->vitals[p].danger <= 0xffu) {
        w.danger = (uint8_t)c->vitals[p].danger;
        w.present |= 1u << KI_WORKING_GATE_DANGER;
    }
    /* 09e58/06c34 SH1, 03d2c increments; native saturates where SH wraps. */
    if (c->boss_death_ticks < 0xffffu) {
        w.boss_death_ticks = c->boss_death_ticks;
        w.present |= 1u << KI_WORKING_GATE_BOSS_DEATH_TICKS;
    }
    /* 06e64 SB gp on every first-bar loss, also when 06e54 skips6229. */
    if (c->round_loser < 2) {
        w.round_loser = (uint8_t)c->round_loser;
        w.present |= 1u << KI_WORKING_GATE_ROUND_LOSER;
    }
    /* 00854/1a1e8 pre-AI sqrtf(dx*dx+dz*dz); with dz==0 binary32 gives exactly
     * |dx|, the live flat producer, with the same <3000 retention and pre-actor
     * phase. Projected stages or unequal depths stay absent. */
    const KiSimulation *s = &g->simulation;
    if ((s->stage < KI1_STAGE_CASTLE_ROOFTOP || s->stage > KI1_STAGE_SKY_PLATFORM) &&
        s->fighters[0].depth_q8 == s->fighters[1].depth_q8 && s->separation_distance_q8 >= 0) {
        w.distance = s->separation_distance_q8;
        w.present |= 1u << KI_WORKING_GATE_DISTANCE;
    }
    if (f->facing == 1 || f->facing == -1) {
        w.facing = (int8_t)(f->facing < 0 ? -2 : 2);
        w.present |= 1u << KI_WORKING_GATE_FACING;
    }
    return w;
}

void ki_game_arcade_clock_match_setup(KiGame *g) {
    /* E6D0 thenE6D8;84fc is outside this source-local initializer slice. */
    g->match_clock = 0x000909c0u;
    g->clock_counter = 0;
}

void ki_game_arcade_clock_warm_clear(KiGame *g) {
    /* 00294's cleared interval contains84f8/84fc but excludes6224. */
    g->match_clock = 0;
    g->clock_half = 0;
}

void ki_game_arcade_clock_branch(KiGame *g, KiSoundSink sound, void *context) {
    /* C08C..C168 only. The original short-circuit byte/halfword gates precede
     * every clock/counter read and warning.9f11 is not part of the byte gate. */
    if (g->combat.danger_lock) {
        return;
    }
    if (g->cpu_ai_state.reserved[8]) {
        return;
    }
    if (g->cpu_ai_state.reserved[10] || g->cpu_ai_state.reserved[11]) {
        return;
    }
    uint32_t clock = g->match_clock;
    if (!clock) {
        return;
    }
    if ((clock == 10 || clock == 30 || clock == 50) && sound) {
        KiSoundEvent e = {g->simulation.tick, 0x8800c0e8u, 430, 0, 0, 1, 0};
        sound(context, &e);
    }
    /* C0F8, C10C and each C13C reload their values after the warning call, so
     * read them after the sink has run, not from an earlier copy. */
    g->clock_counter += 1u;
    if (g->clock_half != 0x2200u) {
        g->clock_half = (uint16_t)((uint32_t)g->clock_half + 0x100u);
    }
    unsigned reload = 70;
    for (unsigned byte = 0; byte < 4; ++byte) {
        unsigned shift = byte * 8u;
        uint32_t mask = UINT32_C(0xff) << shift;
        int next = (int)((g->match_clock >> shift) & 0xffu) - 1;
        /* The SB in the delay slot at C148 always comes before the underflow
         * reload at C14C. Shifts keep the little-endian byte order on every
         * host. */
        g->match_clock = (g->match_clock & ~mask) | ((uint32_t)(uint8_t)next << shift);
        if (next >= 0) {
            return;
        }
        g->match_clock = (g->match_clock & ~mask) | ((uint32_t)reload << shift);
        reload = 9;
    }
    g->match_clock = 9; /* C160: the final borrow sets 9, as the arcade does. */
}

bool ki_game_reset_characters(KiGame *g, unsigned p1, unsigned p2) {
    return ki_game_reset_players(g, p1, p2, 0);
}

static void init_match_players(KiGame *g, unsigned p1, unsigned p2) {
    unsigned characters[2] = {p1, p2};
    for (unsigned p = 0; p < 2; ++p) {
        unsigned ch = characters[p];
        g->simulation.fighters[p].character = ch;
        g->hud.players[p].character = ch;
        g->combat.commands[p].body_palette = ki_combat_default_palette(ch);
        ki_animation_reset(&g->animation[p], ch == KI_CHARACTER_FULGORE);
        if (ch != p || p1 == 2 || p2 == 2) {
            if (ch == KI_CHARACTER_JAGO) {
                g->animation[p] = (KiAnimationState){.rng_state = 0x4a41474f};
            }
            if (ch == KI_CHARACTER_ORCHID) {
                g->animation[p] = (KiAnimationState){.rng_state = 0x4f524348};
            }
            if (ch == KI_CHARACTER_THUNDER) {
                g->animation[p] = (KiAnimationState){.rng_state = 0x5448554e};
            }
            if (ch == KI_CHARACTER_EYEDOL) {
                g->animation[p] = (KiAnimationState){.rng_state = 0x45594544};
            }
            if (ch == KI_CHARACTER_SPINAL) {
                g->animation[p] = (KiAnimationState){.rng_state = 0x5350494e};
            }
            if (ch == KI_CHARACTER_RIPTOR) {
                g->animation[p] = (KiAnimationState){.rng_state = 0x52495054};
            }
            if (ch == KI_CHARACTER_CINDER) {
                g->animation[p] = (KiAnimationState){.rng_state = 0x43494e44};
            }
            if (ch == KI_CHARACTER_GLACIUS) {
                g->animation[p] = (KiAnimationState){.rng_state = 0x474c4143};
            }
            if (ch == KI_CHARACTER_SABREWULF) {
                g->animation[p] = (KiAnimationState){.frame = 5,
                                                     .timer_q8 = 1443,
                                                     .rng_state = 0x53414252,
                                                     .idle_variant = 0,
                                                     .idle_next = 13,
                                                     .script_active = 1};
            }
            if (ch == KI_CHARACTER_COMBO && (p1 == 2 || p2 == 2)) {
                g->animation[p] = (KiAnimationState){.frame = 2,
                                                     .timer_q8 = 813,
                                                     .rng_state = 0x434f4d42,
                                                     .idle_variant = 1,
                                                     .idle_next = 5,
                                                     .script_active = 1};
            }
        }
    }
}

static bool reset_players_scene(KiGame *g, unsigned p1, unsigned p2, unsigned cpu_mask,
                                unsigned stage, const KiProjectedMotion *motion) {
    if (p1 >= KI_CHARACTER_COUNT || p2 >= KI_CHARACTER_COUNT || cpu_mask > 3) {
        return false;
    }
    KiProjectedMotion persistent = motion ? *motion : (KiProjectedMotion){0};
    ki_game_reset(g);
    ki_game_arcade_clock_match_setup(g);
    g->combat.cpu_mask = cpu_mask;
    init_match_players(g, p1, p2);
    if (stage == KI1_STAGE_COLISEUM) {
        ki_simulation_coliseum_reset(&g->simulation);
    }
    if (stage == KI1_STAGE_CANYON) {
        ki_simulation_canyon_reset(&g->simulation);
    }
    if (stage == KI1_STAGE_CASTLE_ROOFTOP || stage == KI1_STAGE_CHICAGO_ROOFTOP ||
        stage == KI1_STAGE_DESERT_ROOFTOP || stage == KI1_STAGE_SKY_PLATFORM) {
        g->simulation.projected_motion = persistent;
        if (stage == KI1_STAGE_CASTLE_ROOFTOP) {
            ki_simulation_castle_rooftop_reset(&g->simulation);
        } else if (stage == KI1_STAGE_CHICAGO_ROOFTOP) {
            ki_simulation_chicago_rooftop_reset(&g->simulation);
        } else if (stage == KI1_STAGE_DESERT_ROOFTOP) {
            ki_simulation_desert_rooftop_reset(&g->simulation);
        } else {
            ki_simulation_sky_platform_reset(&g->simulation);
        }
    }
    ki_combat_orbit_bootstrap(&g->combat, &g->effects, &g->simulation);
    ki_effects_cinder_bootstrap(&g->effects, &g->simulation);
    return true;
}

void ki_game_reset_fight_in_place(KiGame *g, unsigned p1, unsigned p2) {
    assert(p1 < KI_CHARACTER_COUNT && p2 < KI_CHARACTER_COUNT);
    KiSimulation *sim = &g->simulation;
    const KiVitalState player = g->combat.vitals[0];
    const KiHudPlayer player_hud = g->hud.players[0];
    const bool easy_combo_breakers = g->combat.easy_combo_breakers;
    const uint8_t bug_fixes = g->combat.bug_fixes;
    const uint8_t cpu_breaker_frequency = g->combat.cpu_breaker_frequency;
    uint16_t held[2];
    memcpy(held, g->combat.input.held, sizeof held);
    ki_combat_reset_state(&g->combat);
    g->combat.easy_combo_breakers = easy_combo_breakers;
    g->combat.bug_fixes = bug_fixes;
    g->combat.cpu_breaker_frequency = cpu_breaker_frequency;
    memcpy(g->combat.input.held, held, sizeof held);
    memset(&g->cpu_ai_state.reserved[8], 0, 4);

    sim->freeze_actors = false;
    sim->body_push_disabled = sim->stage_fall_eligible = 0;
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *fighter = &sim->fighters[p];
        const KiFighter old = *fighter;
        ki_simulation_reset_fighter(fighter, p);
        fighter->x_q8 = old.x_q8;
        fighter->depth_q8 = old.depth_q8;
        fighter->ground_q8 = old.ground_q8;
        fighter->facing = old.facing;
        const int32_t floor = ki_simulation_ground(sim, p);
        fighter->elevation_q8 = old.elevation_q8 < floor ? floor : old.elevation_q8;
        fighter->shadow_height_q8 = fighter->elevation_q8 - floor;
        fighter->airborne = fighter->shadow_height_q8 > 0;
        g->hud.players[p] = (KiHudPlayer){.life_q8 = 0x7800, .display_q8 = 0x7800};
    }
    if (player.life_q8 && !player.defeated) {
        g->combat.vitals[0].life_q8 = player.life_q8;
        g->combat.vitals[0].second_bar = player.second_bar;
        g->combat.vitals[0].score = player.score;
        g->hud.players[0] = player_hud;
        g->hud.players[0].danger_tip = g->hud.players[0].flash_tip = 0;
    }
    init_match_players(g, p1, p2);
    ki_simulation_project(sim);
    memcpy(sim->prior_fighters, sim->fighters, sizeof sim->prior_fighters);
    ki_effects_reset(&g->effects);
    ki_combat_orbit_bootstrap(&g->combat, &g->effects, sim);
    ki_effects_cinder_bootstrap(&g->effects, sim);
    ki_game_arcade_clock_match_setup(g);
}

bool ki_game_reset_players(KiGame *g, unsigned p1, unsigned p2, unsigned cpu_mask) {
    return reset_players_scene(g, p1, p2, cpu_mask, 0, NULL);
}

bool ki_game_reset_coliseum_players(KiGame *g, unsigned p1, unsigned p2, unsigned cpu_mask) {
    return reset_players_scene(g, p1, p2, cpu_mask, 20, NULL);
}

bool ki_game_reset_canyon_players(KiGame *g, unsigned p1, unsigned p2, unsigned cpu_mask) {
    return reset_players_scene(g, p1, p2, cpu_mask, 5, NULL);
}

bool ki_game_reset_castle_rooftop_players_from(KiGame *g, unsigned p1, unsigned p2,
                                               unsigned cpu_mask, const KiProjectedMotion *motion) {
    return reset_players_scene(g, p1, p2, cpu_mask, 6, motion);
}

void ki_game_castle_rooftop_scene_tick(KiGame *g, int32_t skew) {
    KiSimulation *s = &g->simulation;
    int32_t x[2], z[2];
    /* 16b28 physical actor globals use the same binary32 conversion as14138.
     * Ordinary native planar fighters have original Z=0. */
    for (unsigned p = 0; p < 2; ++p) {
        float world[3];
        ki_simulation_sky_platform_world_point(s->fighters[p].x_q8, s->fighters[p].elevation_q8,
                                               68608 + s->fighters[p].depth_q8, world);
        x[p] = (int32_t)lrintf(world[0] * 65536.0f);
        z[p] = (int32_t)lrintf(world[2] * 65536.0f);
    }
    KiProjectedScene6 *scene = &g->projected_scene6;
    ki_projected_scene6_advance(scene, &s->projected_motion, skew, s->stage_shake, x, z);
    if (KI_COMPACT_CASTLE_ROOFTOP && !s->stage_fall_scene.disabled && !g->projected_flash.level &&
        !scene->screen.flash_request) {
        ki_layered_project_count(&s->projected_motion.camera,
                                 scene->world + KI_CASTLE_ROOFTOP_STATIC_POINTS,
                                 scene->projected + KI_CASTLE_ROOFTOP_STATIC_POINTS,
                                 KI_CASTLE_ROOFTOP_POINTS - KI_CASTLE_ROOFTOP_STATIC_POINTS);
        ki_layered_project_count(&s->projected_motion.camera, scene->world + 442,
                                 scene->projected + 442, 4);
    } else {
        ki_projected_scene6_project(scene, &s->projected_motion, s->projected_actor_scale);
    }
    ki_projected_motion_finish(&s->projected_motion); /*1993c temporarily publishes462.*/
}

bool ki_game_castle_rooftop_scene_init(KiGame *g, const KiProjectedScene6 *seed) {
    if (g->simulation.stage != KI1_STAGE_CASTLE_ROOFTOP || !seed ||
        !ki_projected_scene6_valid(seed, 0)) {
        return false;
    }
    /* Advance once so the first frame shows; the arcade's intro is not modelled. */
    g->projected_scene6 = *seed;
    ki_game_castle_rooftop_scene_tick(g, 0);
    (void)ki_projected_flash_tick(&g->projected_flash, g->projected_scene6.screen.flash_request,
                                  g->simulation.stage_fall_scene.disabled, 0);
    return true;
}

bool ki_game_reset_chicago_rooftop_players_from(KiGame *g, unsigned p1, unsigned p2,
                                                unsigned cpu_mask,
                                                const KiProjectedMotion *motion) {
    return reset_players_scene(g, p1, p2, cpu_mask, 7, motion);
}

bool ki_game_chicago_rooftop_scene_init(KiGame *g, const KiProjectedScene7 *seed) {
    if (g->simulation.stage != KI1_STAGE_CHICAGO_ROOFTOP || !seed ||
        !ki_projected_scene7_valid(seed, 0)) {
        return false;
    }
    /* Copy the scene and advance once, as for stages 8 and 9. */
    g->projected_scene7 = *seed;
    ki_projected_scene7_tick(&g->projected_scene7, &g->simulation.projected_motion, 0, 0);
    return true;
}

bool ki_game_reset_desert_rooftop_players_from(KiGame *g, unsigned p1, unsigned p2,
                                               unsigned cpu_mask, const KiProjectedMotion *motion) {
    return reset_players_scene(g, p1, p2, cpu_mask, 8, motion);
}

bool ki_game_desert_rooftop_scene_init(KiGame *g, const KiProjectedScene8 *seed) {
    if (g->simulation.stage != KI1_STAGE_DESERT_ROOFTOP || !seed ||
        !ki_projected_scene8_valid(seed, 0)) {
        return false;
    }
    /* The scene comes from the assets. Advance once so the first frame
     * shows; the arcade's entrance scripts are not modelled. */
    g->projected_scene8 = *seed;
    ki_projected_scene8_tick(&g->projected_scene8, &g->simulation.projected_motion, 0, 0);
    return true;
}

bool ki_game_reset_sky_platform_players(KiGame *g, unsigned p1, unsigned p2, unsigned cpu_mask) {
    return ki_game_reset_sky_platform_players_from(g, p1, p2, cpu_mask, NULL);
}

bool ki_game_reset_sky_platform_players_from(KiGame *g, unsigned p1, unsigned p2, unsigned cpu_mask,
                                             const KiProjectedMotion *motion) {
    return reset_players_scene(g, p1, p2, cpu_mask, 9, motion);
}

bool ki_game_sky_platform_scene_init(KiGame *g, const float world[KI_SKY_PLATFORM_POINTS][3],
                                     const int32_t seed[KI_SKY_PLATFORM_POINTS][3]) {
    if (g->simulation.stage != KI1_STAGE_SKY_PLATFORM || !world || !seed) {
        return false;
    }
    for (unsigned i = 0; i < KI_SKY_PLATFORM_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            if (!isfinite(world[i][j]) || fabsf(world[i][j]) > 1024.0f) {
                return false;
            }
        }
    }
    memcpy(g->projected_scene.world, world, sizeof g->projected_scene.world);
    memcpy(g->projected_scene.projected, seed, sizeof g->projected_scene.projected);
    g->projected_scene.initialized = 1;
    ki_projected_scene9_tick(&g->projected_scene, &g->simulation.projected_motion.camera);
    return true;
}

bool ki_game_canyon_scene_init(KiGame *g, const uint8_t *bank, size_t bytes) {
    if (!bank || bytes < KI_FX_BYTES) {
        return false;
    }
    KiCanyonGeometryActor seed[4];
    for (unsigned i = 0; i < 4; ++i) {
        for (unsigned j = 0; j < 18; ++j) {
            const uint8_t *p = bank + KI_FX_CANYON_ACTORS + (i * 18 + j) * 4;
            uint32_t word =
                p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
            memcpy(&seed[i].value[j], &word, 4);
        }
    }
    ki_canyon_scene_init(&g->canyon_scene, seed);
    return true;
}

void ki_game_canyon_scene_tick(KiGame *g, const uint8_t *bank) {
    KiCanyonScene *s = &g->canyon_scene;
    assert(s->initialized && bank);
    const KiLayeredCamera *c = &g->simulation.stage_camera.camera;
    ki_canyon_geometry_tick(&s->geometry, c->value[4], bank + KI_FX_COSINES,
                            (const int8_t *)bank + KI_FX_CANYON_FRAME_MAP, s->range, s->inside_y);
    /* Source wrapper projects16 while mode2 publishes8; preserve stale extras
     * and the main mesh camera's count. Rendering consumes this owned result. */
    ki_layered_project_count(c, s->geometry.world, s->geometry.projected, 16);
}

void ki_game_snap_camera(KiGame *g) {
    KiSimulation *s = &g->simulation;
    ki_simulation_snap_camera(s);
    const KiProjectedMotion *m = &s->projected_motion;
    switch (s->stage) {
    case KI1_STAGE_CANYON:
    case KI1_STAGE_COLISEUM:
        if (s->stage == KI1_STAGE_CANYON) {
            ki_layered_project_count(&s->stage_camera.camera, g->canyon_scene.geometry.world,
                                     g->canyon_scene.geometry.projected, 16);
        }
        g->layered_scene.view.origin_x = s->stage_points[0][0] >> 16;
        break;
    case KI1_STAGE_CASTLE_ROOFTOP:
        ki_projected_scene6_project(&g->projected_scene6, m, s->projected_actor_scale);
        break;
    case KI1_STAGE_CHICAGO_ROOFTOP:
        ki_layered_project_count(&m->camera, g->projected_scene7.world,
                                 g->projected_scene7.projected, KI_CHICAGO_ROOFTOP_POINTS);
        break;
    case KI1_STAGE_DESERT_ROOFTOP:
        ki_layered_project_count(&m->camera, g->projected_scene8.world,
                                 g->projected_scene8.projected, KI_DESERT_ROOFTOP_POINTS);
        ki_projected_scene8_sort(&g->projected_scene8);
        break;
    case KI1_STAGE_SKY_PLATFORM:
        ki_projected_scene9_tick(&g->projected_scene, &m->camera);
        break;
    }
}

static bool tick_choices(KiGame *g, const uint8_t *bank, const KiInput in[2], const uint8_t *raw14,
                         const int choices[2], KiParticleRandom rng, void *u, KiSoundSink sound,
                         void *sound_context, const KiCombatAiHintHooks *ai_hints,
                         KiCombatRawActorHooks *raw_actors) {
    TickContext context = {g, bank, rng, u, sound, sound_context, raw_actors, {-1, -1}, 0};
    KiCombatHooks hooks = {
        .context = &context,
        .hit = on_hit,
        .motion = on_motion,
        .order = on_order,
        .idle_entry = on_idle_entry,
        .clear_idle = &context.clear_idle,
        .effects = &g->effects,
        .effect_bank = bank,
        .sound = sound,
        .sound_context = sound_context,
        .ambient = on_ambient,
        .afterimage = on_afterimage,
        .finishing_locks = &g->cpu_ai_state.reserved[8],
        .finishing_victim = g->cpu_ai_state.selector.bytes,
        .contact_attacker =
            raw_actors && raw_actors->stamp_actions ? g->cpu_ai_globals.selection_latch : NULL,
        .fall_victim =
            raw_actors && raw_actors->stamp_actions ? &g->cpu_ai_state.selector.bytes[0x18] : NULL,
        .contact_response =
            raw_actors && raw_actors->stamp_actions ? &g->cpu_ai_state.selector.bytes[0x0c] : NULL,
        .match_clock = &g->match_clock,
        .ai_hints = ai_hints,
        .raw_actors = raw_actors,
        .read_625c = raw_actors ? raw_actors->read_625c : NULL,
        .read_625c_context = raw_actors ? raw_actors->read_625c_context : NULL,
        .read_logical49 = raw_actors ? raw_actors->read_logical49 : NULL,
        .read_logical49_context = raw_actors ? raw_actors->read_logical49_context : NULL,
        .read_vm_group34 = raw_actors ? raw_actors->read_vm_group34 : NULL,
        .vm_group34_context = raw_actors ? raw_actors->vm_group34_context : NULL,
        .sound_calls = raw_actors ? raw_actors->sound_calls : NULL};
    KiSimulation *s = &g->simulation;
    KI_GAME_CRASH_TICK(g, s, in, raw14);
    const bool sky = s->stage == KI1_STAGE_SKY_PLATFORM;
    assert(!sky || g->projected_scene.initialized);
    const bool castle = s->stage == KI1_STAGE_CASTLE_ROOFTOP;
    assert(!castle || g->projected_scene6.initialized);
    const bool chicago = s->stage == KI1_STAGE_CHICAGO_ROOFTOP;
    assert(!chicago || g->projected_scene7.initialized);
    const bool desert = s->stage == KI1_STAGE_DESERT_ROOFTOP;
    assert(!desert || g->projected_scene8.initialized);
    int32_t skew8 = (s->stage == KI1_STAGE_CASTLE_ROOFTOP ||
                     s->stage == KI1_STAGE_CHICAGO_ROOFTOP || s->stage == KI1_STAGE_DESERT_ROOFTOP)
                        ? ki_projected_motion_skew(&s->projected_motion)
                        : 0;
    /* Preserve original sequencing, including effects between finalized motion
     * and new collisions. New effects first advance on the following tick. */
    if (raw14) {
        hooks.working_gates = on_working_gates;
        hooks.working_input14 = g->cpu_ai_output;
    }
    if (raw14) {
        ki_combat_prepare_state_raw(&g->combat, &hooks, s, raw14);
    } else {
        ki_combat_prepare_state(&g->combat, &hooks, s, in);
    }
    ki_effects_begin_tick(&g->effects, s);
    if (!ki_combat_simulate_state_raw_actors(&g->combat, &hooks, s, in)) {
        return false;
    }
    ki_combat_tick_state(&g->combat, &hooks, s, in);
    if (raw_actors && raw_actors->stamp_actions) {
        /* 08CD0 clears 9F28 at collision entry. 0949C publishes the
         * address of the consumed 12-byte attack, not a host pointer. */
        unsigned slot = s->freeze_actors ? 0 : g->combat.last_attack_slot;
        uint32_t address = slot ? 0x88089a48u + 12u * (slot - 1u) : 0;
        for (unsigned i = 0; i < 4; i++) {
            g->cpu_ai_state.selector.bytes[0x10 + i] = (uint8_t)(address >> (i * 8));
        }
    }
    if (raw_actors && raw_actors->opening.pass) {
        ki_simulation_finish_camera(s, raw_actors->frame_clock, raw_actors->opening);
    }
    if (project_effects_this_tick(&context)) {
        ki_effects_project(&g->effects, s);
    }
    ki_combat_announcer_tick(&g->combat, &hooks, s, g->hud.timer || g->hud.timer_fraction);
    ++g->hud.tick;
    for (unsigned p = 0; p < 2; ++p) {
        ki_animation_tick_choice(&g->animation[p], p, &s->fighters[p],
                                 choices ? choices[p] : context.idle_choice[p]);
        /* If the winner ran first, finish its pose before applying 06EE0.
         * The idle draw then belongs to its next actor update. */
        if (context.clear_idle & (1u << p)) {
            g->animation[p].script_active = 0;
        }
        KiHudPlayer *h = &g->hud.players[p];
        const KiVitalState *v = &g->combat.vitals[p];
        h->life_q8 = v->life_q8;
        h->second_bar = v->second_bar;
        h->danger_tip = v->danger >= 20 && !v->defeated;
        h->score = v->score;
        h->flash_tip = g->combat.commands[p].charge_count != 0;
        h->display_q8 -= (int)(h->display_q8 - h->life_q8) >> 3;
        g->previous_held[p] = (in[p].direction < 0   ? 1
                               : in[p].direction > 0 ? 2
                                                     : 0) |
                              (in[p].up ? 4 : 0) | (in[p].down ? 8 : 0) | (in[p].attacks << 4);
    }
    if (s->stage == KI1_STAGE_CANYON) {
        if (!g->canyon_scene.initialized) {
            bool ok = ki_game_canyon_scene_init(g, bank, KI_FX_BYTES);
            assert(ok);
        }
        ki_game_canyon_scene_tick(g, bank);
    }
    if ((s->stage == KI1_STAGE_CANYON || s->stage == KI1_STAGE_COLISEUM) &&
        g->layered_scene.initialized) {
        ki_layered_scene_tick_mode(&g->layered_scene, s->stage_points[0][0] >> 16, s->stage_shake,
                                   s->stage == KI1_STAGE_COLISEUM);
    }
    /* 13C0 updates the actors without drawing a scene. On the next
     * display 14294 and 142AC advance the moving objects twice with the
     * same camera. Screen layers and sorting still run once. */
    const KiProjectedOpening opening = raw_actors ? raw_actors->opening : (KiProjectedOpening){0};
    bool display = !opening.pass || !opening.extra;
    bool twice = opening.pass && opening.double_step;
    if (display && s->stage >= KI1_STAGE_CASTLE_ROOFTOP && s->stage <= KI1_STAGE_DESERT_ROOFTOP &&
        !s->stage_fall_scene.disabled) {
        ki_effects_rooftop_order(&g->effects, s->fighters[0].projection_scale,
                                 s->fighters[1].projection_scale);
    }
    if (display && s->stage == KI1_STAGE_CASTLE_ROOFTOP) {
        if (twice) {
            ki_projected_world6_tick(&g->projected_scene6.objects);
        }
        ki_game_castle_rooftop_scene_tick(g, skew8);
        /* Source lightning is suppressed after the special fall camera takes over.
         * Cross-stage carry acceptance remains separate. */
        unsigned cue =
            ki_projected_flash_tick(&g->projected_flash, g->projected_scene6.screen.flash_request,
                                    s->stage_fall_scene.disabled, 0);
        if (cue && sound) {
            KiSoundEvent e = {s->tick, 0x88018ab4, cue, 0, 0, 1, 0};
            sound(sound_context, &e);
        }
    }
    if (display && s->stage == KI1_STAGE_CHICAGO_ROOFTOP) {
        ki_projected_scene7_monitor_tick(&g->projected_scene7, s->stage_fall_scene.disabled);
        const bool active_fall = s->stage_fall_ticks && !s->stage_fall_scene.disabled;
        if (KI_COMPACT_CHICAGO_FALL && active_fall) {
            ki_projected_scene7_advance(&g->projected_scene7, &s->projected_motion, skew8,
                                        s->stage_shake);
            KI_PROJECT_CHICAGO_FALL(&g->projected_scene7, &s->projected_motion);
        }
        /* Compact geometry projects its own vertices. Keep all screen animation
         * ticks, but avoid projecting 455 unused original vertices in this mode. */
        else if (KI_COMPACT_CHICAGO_ROOFTOP && !s->stage_fall_ticks &&
                 !s->stage_fall_scene.disabled) {
            ki_projected_scene7_advance(&g->projected_scene7, &s->projected_motion, skew8,
                                        s->stage_shake);
        } else {
            ki_projected_scene7_tick(&g->projected_scene7, &s->projected_motion, skew8,
                                     s->stage_shake);
            if (!KI_COMPACT_CHICAGO_FALL && active_fall) {
                ki_projected_scene7_fall_tick(&g->projected_scene7, &s->projected_motion);
            }
        }
    }
    if (display && s->stage == KI1_STAGE_DESERT_ROOFTOP) {
        if (twice) {
            ki_projected_world8_tick(&g->projected_scene8.objects, &s->projected_motion.camera);
        }
        if (KI_COMPACT_DESERT_ROOFTOP) {
            KiProjectedScene8 *scene = &g->projected_scene8;
            ki_projected_scene8_advance(scene, &s->projected_motion, skew8, s->stage_shake);
            ki_layered_project_count(&s->projected_motion.camera,
                                     scene->world + KI_DESERT_ROOFTOP_STATIC_POINTS,
                                     scene->projected + KI_DESERT_ROOFTOP_STATIC_POINTS,
                                     KI_DESERT_ROOFTOP_POINTS - KI_DESERT_ROOFTOP_STATIC_POINTS);
        } else {
            ki_projected_scene8_tick(&g->projected_scene8, &s->projected_motion, skew8,
                                     s->stage_shake);
        }
    }
    if (s->stage == KI1_STAGE_SKY_PLATFORM) {
        ki_projected_scene9_tick(&g->projected_scene, &s->projected_motion.camera);
    }
    ki_combat_stage_fall_tick(&g->combat, &hooks, s);
    /* The arcade's usual path, 130C -> 1434 -> C1C0: the clock runs after the
     * actors and the world, during READY and hit freeze too. The flash and
     * tint work at C020 already ran in announcer_tick. The late Count-driven
     * path at 13C8 is not modelled; the HUD does not drive this clock. */
    ki_combat_round_tick_state(&g->combat);
    ki_game_arcade_clock_branch(g, sound, sound_context);
    return true;
}

void ki_game_tick(KiGame *g, const uint8_t *bank, const KiInput in[2]) {
    (void)tick_choices(g, bank, in, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
}

void ki_game_tick_sound(KiGame *g, const uint8_t *bank, const KiInput in[2], KiSoundSink sound,
                        void *u) {
    (void)tick_choices(g, bank, in, NULL, NULL, NULL, NULL, sound, u, NULL, NULL);
}

bool ki_game_step_sound(KiGame *g, const uint8_t *bank, const KiTickInput *record,
                        const int choices[2], KiParticleRandom rng, void *u, KiSoundSink sound,
                        void *sound_context) {
    if (choices) {
        for (unsigned p = 0; p < 2; ++p) {
            if (choices[p] < -1 ||
                choices[p] >= (g->simulation.fighters[p].character == KI_CHARACTER_CINDER ? 3
                               : g->simulation.fighters[p].character == KI_CHARACTER_SABREWULF
                                   ? 2
                                   : 4)) {
                return false;
            }
        }
    }
    if (record->tick != g->simulation.tick) {
        return false;
    }
    for (unsigned p = 0; p < 2; ++p) {
        if ((record->held[p] | record->pressed[p]) & ~1023u) {
            return false;
        }
    }
    KiInput in[2];
    for (unsigned p = 0; p < 2; ++p) {
        unsigned h = record->held[p], e = record->pressed[p] | (h & ~g->previous_held[p]);
        in[p] = (KiInput){.direction = !!(h & 2) - !!(h & 1),
                          .up = !!(h & 4),
                          .down = !!(h & 8),
                          .attacks = h >> 4,
                          .pressed_attacks = e >> 4,
                          .pressed_up = !!(e & 4)};
    }
    if (!tick_choices(g, bank, in, NULL, choices, rng, u, sound, sound_context, NULL, NULL)) {
        return false;
    }
    for (unsigned p = 0; p < 2; ++p) {
        g->previous_held[p] = record->held[p];
    }
    return true;
}

static bool step_raw_actors(KiGame *g, const uint8_t *bank, uint32_t tick,
                            const uint8_t input14[14], const int choices[2], KiParticleRandom rng,
                            void *u, KiSoundSink sound, void *sound_context,
                            const KiCombatAiHintHooks *ai_hints,
                            KiCombatRawActorHooks *raw_actors) {
    if (!input14 || tick != g->simulation.tick ||
        (raw_actors && ((choices && raw_actors->actor_random) || (raw_actors->slots & ~3u) ||
                        (raw_actors->geometry != KI_RAW_GEOMETRY_LEGACY &&
                         raw_actors->geometry != KI_RAW_GEOMETRY_PREPARED))) ||
        (ki_combat_ai_hints_checked(ai_hints) &&
         (!ki_combat_ai_hints_ready(ai_hints, true) || !raw_actors || raw_actors->slots != 3u))) {
        return false;
    }
    /* Selected source actor bodies currently require an unfrozen update. Reject
     * this unsupported precondition before sampling/history or any game effect. */
    if (raw_actors && raw_actors->slots && g->combat.freeze_ticks) {
        memset(raw_actors->results, 0, sizeof raw_actors->results);
        unsigned p = (raw_actors->slots & 1u) ? 0 : 1;
        raw_actors->results[p] = (KiRawActorPhaseResult){.status = KI_RAW_ACTOR_UNSUPPORTED,
                                                         .source_address = 0x88002a70u};
        return false;
    }
    if (choices) {
        for (unsigned p = 0; p < 2; ++p) {
            if (choices[p] < -1 ||
                choices[p] >= (g->simulation.fighters[p].character == KI_CHARACTER_CINDER ? 3
                               : g->simulation.fighters[p].character == KI_CHARACTER_SABREWULF
                                   ? 2
                                   : 4)) {
                return false;
            }
        }
    }
    /* The 14 bytes at 0x88087280 after sampling and the AI; copied first so
     * the caller may pass g->cpu_ai_output itself. */
    uint8_t raw[14];
    memcpy(raw, input14, sizeof raw);
    memcpy(g->cpu_ai_output, raw, sizeof raw);
    KiInput in[2];
    for (unsigned p = 0; p < 2; ++p) {
        uint32_t w = (uint32_t)raw[p * 4] | (uint32_t)raw[p * 4 + 1] << 8 |
                     (uint32_t)raw[p * 4 + 2] << 16 | (uint32_t)raw[p * 4 + 3] << 24;
        unsigned h = w & 0xffffu, e = w >> 16;
        /* The game's own motion input: opposite directions cancel; history keeps both. */
        in[p] = (KiInput){.direction = (int8_t)(!!(h & 512) - !!(h & 256)),
                          .up = !!(h & 64),
                          .down = !!(h & 128),
                          .attacks = (uint8_t)(h & 63),
                          .pressed_attacks = (uint8_t)(e & 63),
                          .pressed_up = !!(e & 64)};
    }
    return tick_choices(g, bank, in, g->cpu_ai_output, choices, rng, u, sound, sound_context,
                        ai_hints, raw_actors);
}

bool ki_game_step_raw(KiGame *g, const uint8_t *bank, uint32_t tick, const uint8_t input14[14],
                      const int choices[2], KiParticleRandom rng, void *u, KiSoundSink sound,
                      void *sound_context) {
    return step_raw_actors(g, bank, tick, input14, choices, rng, u, sound, sound_context, NULL,
                           NULL);
}

bool ki_game_step_raw_actors(KiGame *g, const uint8_t *bank, uint32_t tick,
                             const uint8_t input14[14], const int choices[2], KiParticleRandom rng,
                             void *u, KiSoundSink sound, void *sound_context,
                             const KiCombatAiHintHooks *ai_hints,
                             KiCombatRawActorHooks *raw_actors) {
    if (!raw_actors) {
        return false;
    }
    return step_raw_actors(g, bank, tick, input14, choices, rng, u, sound, sound_context, ai_hints,
                           raw_actors);
}

bool ki_game_step_reference(KiGame *g, const uint8_t *bank, const KiTickInput *r,
                            const int choices[2], KiParticleRandom rng, void *u) {
    return ki_game_step_sound(g, bank, r, choices, rng, u, NULL, NULL);
}

bool ki_game_step(KiGame *g, const uint8_t *bank, const KiTickInput *r) {
    return ki_game_step_idle_choices(g, bank, r, NULL);
}

bool ki_game_step_idle_choices(KiGame *g, const uint8_t *b, const KiTickInput *r, const int c[2]) {
    return ki_game_step_reference(g, b, r, c, NULL, NULL);
}
