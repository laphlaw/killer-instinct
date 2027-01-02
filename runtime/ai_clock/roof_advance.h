#pragma once
#include "roof_ready.h"
#include "roof_active.h"

typedef struct {
    KiCastleClock observer;
    bool extra;
    unsigned contact;
    uint64_t sound;
} KiRoofCounter;

static bool roof_begin(void *ctx, const KiCpuAiClock *engine, const KiGame *game,
                       const uint8_t trails[2]) {
    KiRoofCounter *p = ctx;
    p->observer = (KiCastleClock){.game = game, .trails = trails, .extra_pass = p->extra};
    return engine->return_cycles != 0;
}

static bool roof_measure(void *ctx, const KiCpuAiClock *engine, const KiGame *game,
                         KiArcadeAiSamples *samples) {
    KiRoofCounter *p = ctx;
    KiCastleClock *c = &p->observer;
    if (c->game != game || c->failed || c->pending_stun || c->pending_jump || c->pending_hint ||
        c->pending_reaction || !c->work.world) {
        return false;
    }
    KiClockCost w = {.base = engine->return_cycles, .elapsed = 51 * p->extra};
    clock_actors(&w, &c->work);
    if (w.failed) {
        return false;
    }
    clock_contact(&w, &c->work.contact);
    if (w.failed || w.elapsed >= 1695456u) {
        return false;
    }
    *samples = w.samples;
    p->contact = w.elapsed;
    p->sound = w.prior_sound;
    return true;
}

/* The origin is the last known exact Compare sample at selection or
 * after a masked sound command. The 34-cycle running allowance with a
 * 128-cycle burst is a calibration for these opening scenes. It is not
 * an architectural bound. Validate service windows on every route. */
typedef struct {
    KiArcadeAiFrame phase;
    KiRoofGate boundary;
    uint64_t origin;
    unsigned pass;
    bool twice;
} KiRoofClock;

typedef struct {
    KiArcadeAiTrial update;
    KiRoofCounter counter;
    KiRoofOrder draw_order;
    KiRoofClock next;
    uint64_t gate, poll;
    KiCpuAiTimerWindow work[2];
    unsigned services;
} KiRoofTrial;

static inline bool roof_service(KiCpuAiTimerWindow *timer, uint64_t *origin, uint64_t last,
                                uint64_t *gate, uint64_t sound, KiRoofTrial *out) {
    const unsigned period = 2 * 0xcb735u;
    if (!*origin || *origin > timer->earliest || timer->earliest > timer->latest ||
        timer->tick >= 60 || timer->latest > last || *gate < last ||
        *gate > UINT64_MAX - 4 * period) {
        return false;
    }
    out->services = 0;
    for (unsigned i = 0; timer->earliest + period <= *gate + 320; i++) {
        uint64_t lo = timer->earliest + period, hi = timer->latest + period;
        if (i >= 2 || lo <= last || hi + 320 >= *gate) {
            return false;
        }
        timer->earliest = lo + 30;
        timer->latest = hi + 64;
        uint64_t intervals = (hi - *origin) / period;
        if (intervals > 512) {
            return false;
        }
        uint64_t cap = *origin + intervals * (period + 34) + 128;
        if (timer->latest > cap) {
            timer->latest = cap;
        }
        /* 3F58 enables interrupts just before returning. A Compare
         * pending throughout the command runs at the first return. */
        if (sound && hi >= sound && lo <= sound + 10249) {
            if (lo <= sound + 320 || hi >= sound + 10000) {
                return false;
            }
            timer->earliest = timer->latest = sound + 10249 + 29;
            *origin = timer->latest;
        }
        if (timer->latest < timer->earliest || timer->latest >= *gate) {
            return false;
        }
        timer->tick = (timer->tick + 1) % 60;
        out->work[out->services++] = *timer;
        *gate += 291 + 11 * (timer->tick == 59);
    }
    return true;
}

/* Borrow the inputs and stage a full update in caller-owned scratch.
 * An extra update consumes the gate but reuses the prior video stamp.
 * Commit the game, driver, drawing order and clock together on success. */
static inline bool ki_roof_advance(KiRoofTrial *out, const KiArcadeAi *ai, const KiGame *game,
                                   const KiCastleBanks *banks, const KiProjectedDrawAsset *mesh,
                                   const KiRoofOrder *draw_order, const KiRoofClock *clock,
                                   const KiTickInput *input) {
    if (!out || !ai || !game || !banks || !mesh || !draw_order || !clock || !input ||
        clock == &out->next || draw_order == &out->draw_order || !banks->effects.data ||
        banks->effects.size < KI_FX_BYTES || !clock->pass || clock->pass > input->tick ||
        input->tick != game->simulation.tick) {
        return false;
    }
    out->next = *clock;
    KiRoofClock *next = &out->next;
    KiArcadeAiFrame *phase = &next->phase;
    KiRoofGate *boundary = &next->boundary;
    KiArcadeAiTrial *trial = &out->update;
    KiRoofCounter *counter = &out->counter;
    bool extra = boundary->extra != 0;
    if (extra && (boundary->frame != phase->frame || boundary->epoch != phase->epoch ||
                  boundary->flip != phase->flip || boundary->extra <= phase->frame)) {
        return false;
    }
    counter->extra = extra;
    next->pass += !extra;
    KiActorWorkHooks actors = ki_castle_actor_hooks(&counter->observer);
    KiCombatWorkHooks combat = ki_castle_combat_hooks(&counter->observer);
    KiArcadeAiModel model = {.context = counter,
                             .work = &actors,
                             .combat = &combat,
                             .begin = roof_begin,
                             .measure = roof_measure};
    /* The entry branch tests the same published facing as flat stages. */
    KiSimulation axes = game->simulation;
    axes.stage = KI1_STAGE_BOXING_GYM;
    bool published;
    if (!ki_simulation_axis_original_flat_published(&axes, &published)) {
        return false;
    }
    uint64_t entry = (extra ? boundary->extra - 20 : phase->frame) + 139 +
                     (axes.fighters[1].facing < 0) - 15 * !published;
    KiProjectedOpening opening = {.pass = next->pass, .extra = extra, .double_step = clock->twice};
    if (!ki_arcade_ai_fit_update(ai, game, banks->effects.data, input, phase, entry, opening,
                                 &model, trial)) {
        return false;
    }
    unsigned n = trial->samples.count;
    uint64_t ret = trial->engine.return_cycles;
    uint64_t last = ret + (n ? trial->samples.offsets[n - 1] : 0);
    out->draw_order = *draw_order;
    out->gate = ret + counter->contact;
    out->poll = 0;
    KiCpuAiTimerWindow timer = extra ? boundary->timer : phase->timer;
    if (extra) {
        out->gate += roof_extra_tail(game, &trial->game, ai->frame_clock);
    } else {
        KiRoofActiveWork w;
        if (!roof_active_work(&w, game, &trial->game, next->pass, clock->twice, ai->frame_clock,
                              banks, mesh, &out->draw_order)) {
            return false;
        }
        out->gate += w.display + w.hud;
    }
    if (!roof_service(&timer, &next->origin, last, &out->gate, counter->sound, out)) {
        return false;
    }
    if (extra) {
        boundary->timer = timer;
    } else if (!ki_roof_gate(boundary, phase->epoch, phase->frame, out->gate, phase->flip, timer)) {
        return false;
    }
    if (extra || !boundary->extra) {
        if (!ki_roof_wait(phase, &out->poll, boundary, extra ? out->gate - boundary->extra : 0)) {
            return false;
        }
        *boundary = (KiRoofGate){0};
    }
    next->twice = extra;
    return true;
}
