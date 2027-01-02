#pragma once
#include "core/simulation/animation.h"
#include "castle_display.h"
#include "altar.h"
#include "altar_sprites.h"

/* Opt-in active-frame provider for the planar Castle pair. The model
 * borrows the provider and the banks until solve_frame returns. Keep
 * each provider at a stable address for the duration of that call. */
typedef struct {
    KiCastleClock clock;
    KiCombatWorkHooks combat;
    KiActorWorkHooks actors;
    const KiCastleBanks *banks;
    unsigned render;
    KiClockService work_sample;
    const KiCpuAiTimerWindow *timer;
} KiCastleProvider;

static bool castle_begin(void *context, const KiCpuAiClock *engine, const KiGame *game,
                         const uint8_t trails[2]) {
    KiCastleProvider *provider = context;
    /* Ops and burst offsets are append-only logs. Every written element
     * is replaced in full before the count admits a read. Clear all the
     * scalar state around the logs, including their counts, on each pass. */
    KiCastleClock *c = &provider->clock;
    const size_t ops = sizeof c->work.fighters[0].ops;
    const size_t a = offsetof(KiCastleClock, work.fighters[0].ops);
    const size_t b = offsetof(KiCastleClock, work.fighters[1].ops);
    const size_t burst = offsetof(KiCastleClock, work.burst.offsets);
    const size_t end = burst + sizeof c->work.burst.offsets;
    uint8_t *data = (uint8_t *)c;
    memset(data, 0, a);
    memset(data + a + ops, 0, b - a - ops);
    memset(data + b + ops, 0, burst - b - ops);
    memset(data + end, 0, sizeof *c - end);
    c->game = game;
    c->trails = trails;
    provider->render = 0;
    return engine && trails && game;
}

/* At an idle draw the animation has selected the entry path, but the
 * observer receives its result only after the draw returns. Ask the
 * same pure selector on the trial. Sabrewulf's later trail draw occurs
 * after both tails, before movement. The full walk checks all draws. */
static unsigned castle_predict(void *context, const KiCpuAiClock *engine, unsigned index) {
    KiCastleProvider *p = context;
    const KiClockWork *w = &p->clock.work;
    if (p->clock.failed || w->player > 1) {
        return 0;
    }
    unsigned actor = w->player;
    const KiClockFighter *f = &w->fighters[actor];
    if (!f->admit || f->frozen) {
        return 0;
    }
    unsigned idle = 0;
    if (!f->tail && !f->n) {
        if (f->script.active || f->script.animation >= KI_ANIM_CROUCH || f->idle) {
            return 0;
        }
        const KiGame *game = p->clock.game;
        idle = ki_animation_idle_entry(&game->animation[actor], actor,
                                       &game->simulation.fighters[actor]);
        if (!idle) {
            return 0;
        }
    } else if (f->tail && (!actor || f->character != KI_CHARACTER_SABREWULF)) {
        return 0;
    }
    KiClockCost *cost = p->banks->observation;
    memset(cost, 0, offsetof(KiClockCost, samples.offsets));
    cost->failed = false;
    cost->base = engine->return_cycles;
    cost->timer = p->timer;
    if (f->movement) {
        /* The type 16 effect takes three draws before its slot is
         * reported. Replay completed slots up to that pending actor. */
        unsigned slot = 2;
        while (slot < 32 && w->slot[slot]) {
            slot++;
        }
        if (slot == 32 || p->clock.game->effects.actors[slot].type != 16) {
            return 0;
        }
        clock_fighters(cost, w, false);
        for (unsigned i = 2; i < slot; i++) {
            clock_effect_slot(cost, w, i);
            if (i >= 6 && i <= 8 && p->clock.game->simulation.stage == KI1_STAGE_CASTLE_INTERIOR) {
                cost->elapsed += castle_bat_stairs(&p->clock.game->effects.actors[i]);
            }
        }
        if (index < cost->samples.count) {
            return 0;
        }
        clock_spread_draws(cost);
        return !cost->failed && index < cost->samples.count ? cost->samples.offsets[index] : 0;
    }
    clock_fighter_pass(cost, w, false, true, idle);
    return !cost->failed && cost->samples.count == index + 1 ? cost->samples.offsets[index] : 0;
}

static bool castle_measure(void *context, const KiCpuAiClock *engine, const KiGame *game,
                           KiArcadeAiSamples *samples) {
    KiCastleProvider *p = context;
    if (p->clock.game != game || p->clock.failed || p->clock.pending_stun ||
        p->clock.pending_jump || p->clock.pending_hint || p->clock.pending_reaction) {
        return false;
    }
    KiClockCost *cost = p->banks->observation;
    if (cost && samples == &cost->samples) {
        if (!castle_measure_samples(game, engine, &p->clock.work, cost, &p->render, p->timer)) {
            return false;
        }
        p->work_sample = cost->work_sample;
        return true;
    }
    return castle_copy_samples(game, engine, &p->clock.work, samples, &p->render, p->timer,
                               &p->work_sample);
}

static bool castle_finish(void *context, const KiGame *before, const KiGame *after,
                          KiArcadeAiProjection *projection, uint32_t *duration) {
    KiCastleProvider *p = context;
    return p->render && p->clock.game == after &&
           ki_castle_display_time(p->banks, &p->clock.work, before, after, p->render, duration) &&
           planar_particle_time(p->banks, after, projection, duration);
}

static uint64_t castle_background_sample(void *, const KiGame *, uint64_t, KiCpuAiTimerWindow);

static inline bool clock_pair_model(KiCastleProvider *provider, const KiCastleBanks *banks,
                                    const KiGame *game, KiArcadeAiModel *model, unsigned *entry) {
    if (!provider || !banks || !game || !model || !entry || !clock_active_pair(game)) {
        return false;
    }
    /* 0854 uses the same planar distance routine as the gym. Only the
     * publication flag affects the 08A8 short path. */
    const KiFighter *f = game->simulation.fighters;
    KiFlatAxis axes;
    if (!ki_flat_axis_measure(&axes, f[0].x_q8, f[0].depth_q8, f[1].x_q8, f[1].depth_q8)) {
        return false;
    }
    *entry = 139 + (f[1].facing < 0) - 15 * !axes.published;
    provider->banks = banks;
    provider->timer = NULL;
    provider->actors = ki_castle_actor_hooks(&provider->clock);
    provider->combat = ki_castle_combat_hooks(&provider->clock);
    *model = (KiArcadeAiModel){
        .context = provider,
        .work = &provider->actors,
        .combat = &provider->combat,
        .begin = castle_begin,
        .measure = castle_measure,
        .finish = castle_finish,
        .max_delay = 64,
        .background_sample = castle_background_sample,
        .predict = banks->observation && game->simulation.stage == KI1_STAGE_CASTLE_INTERIOR
                       ? castle_predict
                       : NULL,
        .observation = banks->observation ? &banks->observation->samples : NULL};
    return true;
}

static inline bool ki_castle_clock_model(KiCastleProvider *provider, const KiCastleBanks *banks,
                                         const KiGame *game, KiArcadeAiModel *model,
                                         unsigned *entry) {
    return game && !clock_layered_stage(game->simulation.stage) &&
           clock_pair_model(provider, banks, game, model, entry);
}

/* 1460 draws six zeroes at B898, followed by both Castle nameplates.
 * The optional prompt precedes all eight calls. Resolve a deadline from
 * the end of the pass so either prompt phase uses the same spans. */
static unsigned castle_label_delay(const KiCastleBanks *banks, unsigned back) {
    unsigned index, offset;
    if (back <= 3024) {
        index = 22;
        offset = 3024 - back;
    } else if (back <= 5410) {
        index = 10;
        offset = 5410 - back;
    } else if (back <= 10709) {
        index = 0;
        offset = (10709 - back) % 888;
    } else {
        return 0;
    }
    /* 107A8 checks the sprite pointer before saving the caller.
     * The score digit call starts at offset zero. */
    if (!index && offset < 13) {
        return 30 + 12 - offset;
    }
    /* 107F0..10800 takes the ordinary vertical-origin branch.
     * The horizontal extent check branches to 10A68. */
    if (!index && offset >= 18 && offset < 23) {
        return 30 + 22 - offset;
    }
    /* 10B4C checks the row limit and resumes at 10B6C. */
    if (!index && offset >= 119 && offset < 128) {
        return 30 + 127 - offset;
    }
    if (!index && offset >= 90 && offset < 99) {
        return 30 + 98 - offset;
    }
    /* 1091C reads the width. B898 resumes after the zero glyph. */
    if (!index && offset >= 50 && offset < 59) {
        return 30 + 58 - offset;
    }
    /* B87C follows the address load for the next zero. */
    if (!index && offset >= 862 && offset < 869 && back > 5410 + 888) {
        return 30 + 868 - offset;
    }
    if (!index && offset >= 800 && offset < 802) {
        return 30 + 801 - offset;
    }
    unsigned pos = ki_hud_offsets[index];
    return altar_sprite_delay(banks->hud.data + pos, KI_HUD_BYTES - pos, false, offset);
}

/* B4AC unrolls four filled pixels. Each load or branch terminates a
 * group. B5D4 shades the gap with a seven-cycle loop. Only full-height
 * bars with no flashing tip enter this model. */
static unsigned castle_bar_delay(const KiGame *g, unsigned t, unsigned offset) {
    unsigned start = 87;
    for (unsigned i = 0; i < 2; ++i) {
        const KiHudPlayer *h = &g->hud.players[i];
        start += 2 * h->second_bar;
        if (h->life_q8 <= 8192) {
            start += 5 + 3 * !!(t & 4);
        }
        unsigned n = (h->display_q8 + 128) >> 8;
        if (n > 120 || h->flash_tip || (n ? h->danger_tip : h->life_q8) || offset < start) {
            return 0;
        }
        static const unsigned suffix[] = {0, 10, 17, 24};
        unsigned fill = 34 * (n / 4) + suffix[n % 4];
        unsigned gap = 120 - n;
        /* At zero life B48C goes directly to B5C8 on every
         * row, skipping six instructions and the danger tip. */
        unsigned row = 22 + fill + (gap ? 1 + 7 * gap : 0) - 6 * !n;
        if (offset < start + 7 * row - 12) {
            unsigned x = (offset - start) % row;
            if (x < fill) {
                unsigned k = x % 34;
                if (!k || k == 10 || k == 17 || k == 24) {
                    return 30;
                }
                unsigned last = k < 10 ? 9 : k < 17 ? 16 : k < 24 ? 23 : k < 31 ? 30 : 33;
                return 30 + last - k;
            }
            unsigned gap_start = n ? fill + 11 : 5;
            if (x >= gap_start && x < gap_start + 7 * gap) {
                unsigned k = (x - gap_start) % 7;
                return 30 + (!k ? 0 : k < 4 ? 3 - k : 6 - k);
            }
            return 0;
        }
        start += 7 * row + 78;
    }
    return 0;
}

/* C2B0 draws the two clock digits from the same validated HUD bank.
 * Work backwards from the end so byte borrows do not shift the origin. */
static unsigned castle_digit_delay(const KiGame *g, const KiCastleBanks *banks, unsigned t,
                                   unsigned back) {
    KiCastleDisplay d = {.banks = banks};
    for (unsigned shift = 8; shift <= 16; shift += 8) {
        unsigned digit = (g->match_clock >> shift) & 255;
        unsigned length = castle_clock_glyph(&d, t, digit);
        if (d.failed || back < 1310) {
            return 0;
        }
        if (back > length + 1310) {
            back -= length + 53;
            continue;
        }
        unsigned due = length + 1310 - back;
        const uint8_t *r = banks->hud.data + ki_hud_offsets[12 + digit];
        unsigned rows = r[6];
        if (r[2] + 19u <= rows) {
            return 0;
        }
        /* The final 123D4 branch reaches the return at 10D0C. */
        if (due + 5 >= length && due + 2 < length) {
            return 30 + length - 3 - due;
        }
        /* The digit shares the width load with full-scale sprites. */
        if (due >= 50 && due < 60) {
            return 30 + 59 - due;
        }
        /* 10B6C follows the upper limit test. */
        if (due >= 120 && due < 130) {
            return 30 + 129 - due;
        }
        unsigned pos = 159;
        unsigned skip = r[2] > 81 ? r[2] - 81 : 0;
        if (skip >= rows) {
            return 0;
        }
        r += 8;
        if (skip) {
            /* Same 100-row viewport as castle_clock_glyph. The last
             * skipped row jumps directly to 10BD8. */
            if (due >= pos && due < pos + 16 * (skip - 1)) {
                unsigned k = (due - pos) % 16;
                if (k == 10) {
                    return 30; /* 10B84 completes the row-length load. */
                }
            }
            pos += 10 + 16 * (skip - 1);
            rows -= skip;
            while (skip--) {
                r += *r;
            }
        }
        for (unsigned y = 0; y < rows; ++y) {
            /* A blank row branches to 123D4 with no pixel work.
             * 12400 loads its length before the 12418 test. */
            if (*r == 1 && due >= pos + 5 && due < pos + 13) {
                return 30 + pos + (due < pos + 10 ? 9 : 12) - due;
            }
            pos += 18;
            for (unsigned j = 1; j < *r;) {
                unsigned pixels = r[j + 2];
                /* 12458..12484 advances in groups of 1, 1, 2, 5, 3. */
                if (due >= pos + 3 && due < pos + 3 + pixels * 12) {
                    unsigned k = (due - pos - 3) % 12;
                    return 30 + (k < 2 ? 0 : k < 4 ? 3 - k : k < 9 ? 8 - k : 11 - k);
                }
                j += pixels + 3;
                pos += 10 + pixels * 12;
            }
            /* 12488 branches to 123D4 at the end of a nonempty row. */
            if (*r != 1 && due + 7 >= pos && due + 5 < pos) {
                return 30 + pos - 6 - due;
            }
            r += *r;
        }
        break;
    }
    return 0;
}

/* 236C8 calls 25AC8 for the flashing prompt. The full-scale
 * sprite contains opaque runs only, with bit 7 marking row ends. */
static unsigned castle_prompt_delay(bool freeplay, unsigned prompt, unsigned offset) {
    unsigned copy = 79 + prompt;
    if (offset >= copy && offset < copy + 31 * 6) {
        unsigned phase = (offset - copy) % 6;
        return 30 + (phase == 0 ? 0 : phase < 3 ? 2 - phase : 5 - phase);
    }
    /* B66C reads the first, inactive slot. Its branch is followed
     * by the five instructions at B7B4 that advance to slot two. */
    if (offset >= copy + 196 && offset < copy + 204) {
        unsigned phase = offset - copy - 196;
        return 30 + (phase == 0 ? 0 : phase < 3 ? 2 - phase : 7 - phase);
    }
    unsigned pos = 329 + 11 * freeplay + 155;
    if (prompt < 3430 || offset < pos) {
        return 0;
    }
    const uint8_t *span = freeplay ? ki_castle_start : ki_castle_coin;
    unsigned count = freeplay ? sizeof ki_castle_start : sizeof ki_castle_coin;
    bool row = true;
    for (unsigned i = 0; i < count; ++i) {
        if (row) {
            pos += 19;
            if (offset < pos) {
                return 0;
            }
        }
        row = span[i] & 128;
        unsigned delay = castle_full_run_delay(&pos, offset + 1, span[i] & 127, 0, 0, !row);
        if (delay) {
            return delay;
        }
    }
    return 0;
}

static unsigned castle_hud_delay(const KiGame *g, const KiCastleBanks *banks,
                                 const KiClockWork *w, unsigned offset) {
    if (offset < w->intro) {
        unsigned round = g->combat.round_ticks;
        if (round && round <= 16 && offset >= 290) {
            /* C450 shrinks the second label after the 94th pass.
             * Its two axes share a scale and the colour call leaves
             * ten cycles in the caller. */
            const KiComboGlyph *label = &ki_combo_ready[1];
            KiCastleDisplay d = {.banks = banks, .target = offset + 1 - 290};
            KiCastleSprite o = {.sx = 160 << 16, .sy = (int)(round * 1344) << 8,
                                .scale = round * 256, .stretch = 4096};
            unsigned span = castle_scaled_body(&d, &o, banks->combo.data + label->offset,
                                               label->bytes);
            return !d.failed && w->intro == span + 300 ? d.lag : 0;
        }
        /* At full scale C450 uses the regular colour loop. Exclude
         * voice, shrinking and alternate label paths. */
        if (w->intro != 22463 || offset < 280) {
            return 0;
        }
        const KiComboGlyph *label = &ki_combo_ready[0];
        return altar_sprite_delay(banks->combo.data + label->offset, label->bytes, false,
                                  offset - 280);
    }
    offset -= w->intro;
    if (offset < w->scores) {
        unsigned back = w->scores - offset;
        unsigned prompt = castle_prompt_work(banks, g->simulation.tick);
        if (back > 10709) {
            unsigned delay = castle_prompt_delay(banks->freeplay, prompt, offset);
            if (delay) {
                return delay;
            }
        }
        const KiAnnouncerState *a = &g->combat.announcer;
        unsigned setup = prompt + !!(a->music_flags & 4);
        if (back <= 10709 || w->scores == 11096 + setup) {
            return castle_label_delay(banks, back);
        }
        /* B66C visits both slots after the optional prompt. Subtract
         * the BC5C return and score tail to locate the 107A8 call.
         * The run decoder uses one-based positions. */
        if (a->timer[1] > 48 && offset >= setup + 268 && back > 10813) {
            KiCastleDisplay d = {.banks = banks};
            unsigned span = castle_combo_work(&d, a->timer[1], a->count[1], offset + 1 - setup - 268);
            if (!d.failed && w->scores == 11096 + setup + span) {
                return d.lag;
            }
        }
        return 0;
    }
    unsigned t = g->simulation.tick - 1;
    if (t >= 34 && offset >= w->scores + 11000) {
        unsigned delay = castle_digit_delay(g, banks, t, w->hud - w->intro - offset);
        if (delay) {
            return delay;
        }
    }
    return t < 32 ? 0 : castle_bar_delay(g, t, offset - w->scores);
}

/* Shadows are submitted before the colour priority walk. The
 * measured span already includes pose and height dependent setup. */
static unsigned castle_shadow_delay(const KiGame *g, const KiCastleBanks *b, const KiClockWork *w,
                                    unsigned offset, unsigned i) {
    const KiFighterGroup *group;
    unsigned frame;
    KiCastleSprite o;
    if (i < 2) {
        const KiFighter *f = &g->simulation.fighters[i];
        KiFighterVisual v = ki_game_visual(g, i);
        group = castle_body_group(g, f->character, v.group);
        frame = v.frame;
        o = (KiCastleSprite){.x = f->x_q8, .sx = f->screen_x_q16, .sy = f->screen_y_q16,
                             .height = f->shadow_height_q8, .scale = f->projection_scale,
                             .mirror = f->facing < 0};
    } else {
        const KiEffect *e = &g->effects.actors[i + 4];
        group = ki_fighter_body_group(KI_CHARACTER_SABREWULF, 150);
        frame = e->frame;
        o = (KiCastleSprite){.x = e->x, .sx = e->sx, .sy = e->sy, .height = e->shadow_height,
                             .scale = e->scale, .mirror = e->facing < 0};
    }
    if (!group) {
        return 0;
    }
    KiCastleDisplay d = {.banks = b, .target = offset - w->shade[i].start + 1};
    KiClockSpriteFrame raw = castle_fighter_frame(&d, group, false, frame);
    unsigned length = castle_frame_cost(&d, i, KI_CASTLE_SHADE, o, 4096, raw, false);
    return !d.failed && length == w->shade[i].length ? d.lag : 0;
}

/* 1A84 reads the priority array backwards. Walk from 1308 to the
 * colour call containing the deadline, after the terminal 2424 pass. */
static inline unsigned castle_color_delay(const KiGame *g, const KiCastleBanks *b,
                                          const KiClockWork *w, uint64_t end, uint64_t due) {
    if (due >= end) {
        return castle_hud_delay(g, b, w, due - end);
    }
    /* 1B04 calls 2424 with 200 inactive records. Each iteration
     * consists of a load and two branches, ending 19 cycles before
     * 1308 after the final iteration. */
    if (end - due > 19 && end - due <= 1819) {
        unsigned x = (1819 - (end - due)) % 9;
        return 30 + (!x ? 0 : x < 3 ? 2 - x : 8 - x);
    }
    if (end - due < 1863) {
        return 0;
    }
    if (end - due <= w->display) {
        unsigned offset = w->display - (end - due);
        unsigned pulse = g->combat.announcer.danger_dialog;
        if (pulse) {
            /* 153C precedes all shadow work. 15B0 resumes at the load
             * or 15B4 after it. The remaining twelve instructions form
             * one group. 182C adds a cycle on the falling half. */
            unsigned fold = ((pulse + 1) & 63) >= 32;
            if (offset > 64 && offset < 13 * 19200) {
                unsigned phase = (offset + 30 - 8 - fold) % 13;
                return phase <= 1 ? 30 : 43 - phase;
            }
            if (offset < 249640 + fold) {
                return 0;
            }
            offset -= 249640 + fold;
        }
        for (unsigned i = 0; i < 6; ++i) {
            if (w->shade[i].length && offset >= w->shade[i].start &&
                offset - w->shade[i].start < w->shade[i].length) {
                return castle_shadow_delay(g, b, w, offset, i);
            }
        }
    }
    uint64_t back = end - due - 1863;
    for (unsigned k = 0; k < 32; ++k) {
        unsigned slot = g->effects.order[k];
        if (slot >= 32) {
            return 0;
        }
        unsigned span = w->color_work[slot];
        if (back > span) {
            back -= span;
            continue;
        }
        unsigned offset = span - back;
        /* The priority walk enters 1A84 from the previous slot. */
        if (span > 24 && offset >= 8 && offset < 12) {
            return 30 + 11 - offset;
        }
        if (span == 24 && offset >= 6) {
            /* 1AE4 loads the saved priority cursor. 1AF4 loops to
             * 1A84, then the non-fighter branch leads to 1AA4. */
            unsigned next = offset < 8 ? 8 : offset < 12 ? 12 : offset < 13 ? 13 :
                            offset < 16 ? 16 : offset < 19 ? 19 : 24;
            return 30 + next - offset - 1;
        }
        /* 2018..202C copies the active slot in 32 doublewords,
         * with separate load, store and taken branch groups. */
        unsigned start = slot < 2 ? 57 : 53;
        if (span > start + 192 && offset >= start && offset < start + 31 * 6) {
            unsigned phase = (offset - start) % 6;
            return 30 + (phase == 0 ? 0 : phase < 3 ? 2 - phase : 5 - phase);
        }
        if (slot >= 2) {
            const KiEffect *e = &g->effects.actors[slot];
            bool fixed = slot == 5 && e->type == 24 &&
                         g->simulation.stage == KI1_STAGE_CASTLE_INTERIOR;
            bool bat = slot <= 4;
            bool glow = e->type == 18 && e->group == 85;
            bool body = e->type == 18 && (glow || e->group == 150);
            bool flash = e->type == 21 || e->type == 26;
            if (!bat && !fixed && !body && !flash && e->type != 29 && e->type != 17) {
                return 0;
            }
            unsigned overhead = bat || fixed ? 280 : 280 + 12 * (e->group != 62 && e->group != 6) +
                                                  8 * flash;
            if (glow) {
                overhead += 82 - 2 * (e->frame == 1);
            }
            if (span < overhead + back) {
                return 0;
            }
            KiCastleDisplay d = {.banks = b, .target = span - overhead - back + 1};
            KiCastleSprite o = {.sx = e->sx,
                                .sy = e->sy,
                                .scale = e->scale,
                                .stretch = e->stretch_x ? e->stretch_x : 4096,
                                .mirror = e->facing < 0,
                                .stationary = fixed,
                                .headers_only = bat || fixed};
            unsigned sy = e->stretch_y ? e->stretch_y : 4096;
            unsigned len;
            if (body) {
                const KiFighterGroup *group = glow ? ki_fighter_glow_group(KI_CHARACTER_SABREWULF, 85)
                                                   : ki_fighter_body_group(KI_CHARACTER_SABREWULF, 150);
                KiClockSpriteFrame raw = castle_fighter_frame(&d, group, glow, e->frame);
                if (glow) {
                    /* The additive call precedes the 21-cycle return
                     * from the glow dispatch to the priority walk. */
                    d.target += 21;
                }
                len = castle_frame_cost(&d, slot, glow ? KI_CASTLE_GLOW : KI_CASTLE_BODY, o, sy,
                                        raw, glow);
            } else {
                unsigned size = sizeof ki_castle_runs;
                const uint8_t *data = bat || fixed ? ki_castle_runs
                                          : castle_effect_data(&d, e->type, e->group, &size);
                if (!data) {
                    return 0;
                }
                if (fixed) {
                    unsigned base = castle_word(data + 4);
                    if (base >= size) {
                        return 0;
                    }
                    data += base;
                    size -= base;
                }
                unsigned frame = e->frame;
                if (!frame && e->type == 17 && (e->group == 1 || e->group == 51)) {
                    frame = 1;
                }
                len = castle_display_call(&d, slot, KI_CASTLE_BODY, o, sy, data, size, frame, flash);
            }
            if (!d.failed && len == span - overhead && bat && o.scale == 4096 &&
                d.target == 117) {
                return 30; /* 10B08 after the ordinary bat setup. */
            }
            /* 107A8..107D8 ends at the first register save. */
            if (!d.failed && len == span - overhead && !glow && d.target <= 13) {
                return 30 + 13 - d.target;
            }
            if (!d.failed && len == span - overhead && !glow && d.target == 15) {
                return 30; /* 107E4 immediately after the second register save. */
            }
            return !d.failed && len == span - overhead ? d.lag : 0;
        }
        if (span < 284 || back > span - 284) {
            return 0;
        }
        const KiFighter *f = &g->simulation.fighters[slot];
        KiFighterVisual v = ki_game_visual(g, slot);
        if (v.glow >= 200 || f->projection_scale != 4096) {
            return 0;
        }
        const KiFighterGroup *group = castle_body_group(g, f->character, v.group);
        if (!group) {
            return 0;
        }
        if (v.glow) {
            /* 1DCC submits the additive group first. 1DD4..1E64
             * restores the body arguments before the second call. */
            unsigned start_glow = 284 + 89 - 2 * (v.frame == 1) - 29;
            if (offset < start_glow) {
                return 0;
            }
            KiCastleDisplay glow = {.banks = b, .target = offset - start_glow + 1};
            const KiFighterGroup *light = ki_fighter_glow_group(f->character, v.glow);
            KiClockSpriteFrame sprite = castle_fighter_frame(&glow, light, true, v.frame);
            KiCastleSprite o = {.sx = f->screen_x_q16, .sy = f->screen_y_q16,
                                .scale = 4096, .stretch = 4096, .mirror = f->facing < 0};
            unsigned cycles = castle_frame_cost(&glow, slot, KI_CASTLE_GLOW, o, 4096, sprite, true);
            if (glow.failed || cycles + start_glow + 29 > span) {
                return 0;
            }
            if (glow.target <= cycles) {
                return glow.lag;
            }
            span -= cycles + start_glow + 29 - 284;
            if (back > span - 284) {
                return 0;
            }
        }
        KiCastleDisplay d = {.banks = b};
        KiClockSpriteFrame raw = castle_fighter_frame(&d, group, false, v.frame);
        if (d.failed || !raw.data) {
            return 0;
        }
        if (castle_cost_at(&d, raw.data, raw.bytes, 4096, f->facing < 0, 0) != span - 284) {
            KiCastleSprite o = {.sx = f->screen_x_q16, .sy = f->screen_y_q16,
                                .mirror = f->facing < 0};
            d.target = span - 284 - back + 1;
            unsigned len = castle_regular(&d, &o, raw.data, raw.bytes);
            return !d.failed && len == span - 284 ? d.lag : 0;
        }
        if (d.failed) {
            return 0;
        }
        return altar_sprite_delay(raw.data, raw.bytes, f->facing < 0, span - 284 - back);
    }
    /* The first 2424 call scans the same 200 inactive records.
     * Its final load is followed by the return and priority setup,
     * 12 cycles shorter here than the priority slot accounting. */
    if (back > 7 && back <= 1807) {
        unsigned phase = (1807 - back) % 9;
        return 30 + (!phase ? 0 : phase < 3 ? 2 - phase : 8 - phase);
    }
    return 0;
}

/* A decoder deadline rounds monotonically to the next instruction
 * group. For the unmasked Castle sprite and HUD pass, use the empirical
 * 30..42 envelope (13 cycles including the multiply and delay slot in
 * the full-scale run at 110A0). Keep the generic window at transitions.
 * READY excludes the masked voice interval. */
static inline void castle_work_timer(KiCpuAiTimerWindow *timer, KiCpuAiTimerWindow prior,
                                     const KiCastleBanks *banks, const KiGame *game,
                                     uint64_t scene, uint64_t end, unsigned display,
                                     const KiClockWork *work) {
    uint64_t lo = prior.earliest + 2 * 0xcb735u, hi = prior.latest + 2 * 0xcb735u;
    if (timer->tick != (prior.tick + 1) % 60 || timer->earliest != lo + 30 ||
        timer->latest != hi + 64) {
        return;
    }
    /* 1300..1844 starts with a short prologue, then the first fighter
     * lookup. No divide or sprite inner loop is reachable here. */
    if (lo >= end && hi < end + 128) {
        /* At the 17E4 entry boundary the call group is complete. */
        timer->latest = hi + (hi == end + 4 ? 30 : 40);
        return;
    }
    /* 125EC writes back two cache lines every five cycles.
     * The register restores at 12600 occupy the final five.
     * Exclude deadlines during the first and last iterations. */
    if (lo == hi && lo + 1280 > end + display && lo + 10 < end + display) {
        unsigned back = end + display - lo;
        timer->latest = timer->earliest = lo + 30 + (back - 1) % 5;
        return;
    }
    if (lo > end + 320 && hi + 320 < end + display) {
        unsigned lower = castle_color_delay(game, banks, work, end + work->display, lo);
        unsigned upper = castle_color_delay(game, banks, work, end + work->display, hi);
        lower = lower ? lower : 30;
        /* Retain the shorter empirical bound only in the HUD tail,
         * outside the unrolled health bars and score sprites. */
        bool tail = hi >= end + work->display + work->intro + work->scores + 14800;
        /* Clipped additive glyphs can take 43 cycles to 11900.
         * Keep a wider bound for unresolved combo instruction groups. */
        bool combo = game->combat.announcer.timer[1] > 48 &&
                     hi >= end + work->display + work->intro &&
                     hi < end + work->display + work->intro + work->scores;
        upper = upper ? upper : tail ? 36 : combo ? 47 : 42;
        if (lo + lower <= hi + upper && hi + upper <= timer->latest) {
            timer->earliest = lo + lower;
            timer->latest = hi + upper;
        }
        return;
    }
    if (lo >= end || !banks->motion) {
        return;
    }
    unsigned stage = KI1_STAGE_CASTLE_INTERIOR;
    /* CE00..CE0C runs the camera divide and two address loads.
     * The interrupt resumes at CE10 before the map clamp. */
    if (lo >= scene + 77 && hi < scene + 81) {
        timer->latest = timer->earliest = scene + 81 + 29;
        return;
    }
    unsigned view = game->simulation.camera_x_q8 / ki_planar_motion[stage]->divisor;
    /* The background provider clamps the terminal camera at map 99.
     * Apply that same clamp before selecting decoder instructions. */
    if (view > 792) {
        view = 792;
        ++scene; /* 30B10 delays the remaining decoder by one cycle. */
    }
    if (hi < scene) {
        return;
    }
    unsigned lower = lo < scene ? 0 : planar_decode_delay(view, lo - scene, stage, banks->motion);
    unsigned upper = hi >= end ? 0 : planar_decode_delay(view, hi - scene, stage, banks->motion);
    lower = lower ? lower : 30;
    upper = upper ? upper : 64;
    if (lo + lower >= timer->earliest && hi + upper <= timer->latest &&
        lo + lower <= hi + upper) {
        timer->earliest = lo + lower;
        timer->latest = hi + upper;
    }
}

static uint64_t castle_background_sample(void *context, const KiGame *game, uint64_t base,
                                         KiCpuAiTimerWindow prior) {
    const KiCastleProvider *p = context;
    const KiClockWork *w = &p->clock.work;
    uint64_t end = base + p->render, scene = end - w->background + 2;
    uint64_t due = prior.earliest + 2 * 0xcb735u;
    if (due < scene || due + 64 >= end || prior.earliest != prior.latest) {
        return 0;
    }
    KiCpuAiTimerWindow sample = {due + 30, due + 64, (prior.tick + 1) % 60};
    castle_work_timer(&sample, prior, p->banks, game, scene, end, w->display + w->hud, w);
    return sample.earliest == sample.latest ? sample.earliest : 0;
}

/* 1358 clears each row in three stores followed by the branch.
 * Only the first add and the branch leave a second cycle pending.
 * Use the gate without the handler itself when measuring backwards. */
static inline void castle_clear_timer(KiCpuAiTimerWindow *timer, KiCpuAiTimerWindow prior,
                                      uint64_t gate) {
    uint64_t lo = prior.earliest + 2 * 0xcb735u, hi = prior.latest + 2 * 0xcb735u;
    if (lo + 1400 > gate && hi + 48 < gate) {
        unsigned a = (gate - lo) % 6, b = (gate - hi) % 6;
        timer->earliest = lo + 30 + (a == 2 || a == 4);
        timer->latest = hi + 30 + (b == 2 || b == 4);
    }
}

/* A second service in the wait rounds the refined first sample to
 * the next six-cycle poll. Keep the original bounds on any mismatch. */
static inline void castle_wait_timer(KiCpuAiTimerWindow *timer, KiCpuAiTimerWindow mid,
                                     uint64_t gate) {
    const unsigned period = 2 * 0xcb735u;
    uint64_t phase = gate + 18;
    if (mid.earliest + period < phase) {
        return;
    }
    uint64_t a = phase + 6 * ((mid.earliest + period + 30 - phase + 5) / 6);
    uint64_t b = phase + 6 * ((mid.latest + period + 30 - phase + 5) / 6);
    if (a >= timer->earliest && b <= timer->latest && a <= b) {
        timer->earliest = a;
        timer->latest = b;
    }
}

static inline void ki_castle_decode_timer(const KiCastleProvider *p, KiCpuAiTimerWindow *timer,
                                          KiCpuAiTimerWindow prior, KiArcadeAiTrial *trial) {
    if (trial->next.gate_before == trial->next.gate_after) {
        uint64_t end = trial->engine.return_cycles + p->render;
        const unsigned period = 2 * 0xcb735u;
        const KiClockWork *work = &p->clock.work;
        bool twice = timer->tick == (prior.tick + 2) % 60;
        /* A post-poll interrupt already supplied the exact 26754
         * sample. It cannot be rounded to an earlier wait poll. */
        if (twice && trial->next.frame % 1695456u >= 291) {
            return;
        }
        if (twice && p->work_sample.first && !trial->samples.serviced_sound) {
            uint64_t base = trial->engine.return_cycles;
            KiCpuAiTimerWindow first = {base + p->work_sample.first, base + p->work_sample.last,
                                         (prior.tick + 1) % 60};
            castle_wait_timer(timer, first, trial->next.gate_before);
            trial->next.timer = *timer;
            return;
        }
        if (twice && (trial->samples.serviced_contact || trial->samples.serviced_sound)) {
            return;
        }
        /* Keep the intermediate work service separate. Only after
         * refining it can we round the second deadline to a wait poll. */
        KiCpuAiTimerWindow mid = {prior.earliest + period + 30, prior.latest + period + 64,
                                  (prior.tick + 1) % 60};
        castle_work_timer(twice ? &mid : timer, prior, p->banks, &trial->game,
                          end - work->background + 2, end, work->display + work->hud, work);
        uint64_t gate = trial->gate;
        if (!twice && timer->tick == (prior.tick + 1) % 60) {
            castle_clear_timer(timer, prior, gate);
        }
        /* An unmasked first service entirely before the background
         * pass uses the shorter actor instruction groups. */
        if (twice && prior.latest + period < end - work->background) {
            mid.latest = prior.latest + period + 40;
        }
        if (twice) {
            castle_wait_timer(timer, mid, trial->next.gate_before);
        }
        trial->next.timer = *timer;
    } else {
        /* Both gate orders already give the same next video edge.
         * A single deadline after 1358 can only encounter the clear,
         * the gate test, or the six-cycle poll. Beyond 1408 the last
         * possible sample is the next polling boundary plus 30. */
        uint64_t gate = trial->next.gate_before;
        uint64_t first = prior.earliest + 2 * 0xcb735u;
        uint64_t last = prior.latest + 2 * 0xcb735u;
        if (timer->tick == (prior.tick + 1) % 60 && first + 1400 > gate) {
            uint64_t upper = timer->latest;
            if (last + 48 < gate) {
                castle_clear_timer(timer, prior, gate);
                upper = timer->latest;
            } else if (last > gate + 48) {
                uint64_t phase = gate + 18;
                upper = phase + 6 * ((last + 30 - phase + 5) / 6);
            }
            if (upper >= timer->earliest && upper < timer->latest) {
                timer->latest = upper;
                trial->next.timer = *timer;
            }
        }
    }
}
