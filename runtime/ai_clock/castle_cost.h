#pragma once
#include "runtime/arcade_ai.h"
#include "core/stages.h"
#include "work.h"
#include <stdlib.h>
#include <string.h>
#include "build/generated/audio_data.h"

/* Castle Interior single-player profile. All times are relative to
 * the current CPU return except the phase of paired sound commands. */
typedef struct {
    unsigned first, last; /* Service samples relative to the CPU return. */
} KiClockService;

static KiClockService clock_service(uint64_t base, uint64_t first, uint64_t last) {
    if (first <= base || last < first || last - base >= 1695456) {
        return (KiClockService){0};
    }
    return (KiClockService){first - base, last - base};
}

typedef struct {
    uint64_t base, elapsed, prior_sound;
    KiClockService work_sample;
    const KiCpuAiTimerWindow *timer;
    KiArcadeAiSamples samples;
    bool failed;
} KiClockCost;

static void clock_draw(KiClockCost *c, unsigned delay, bool damage) {
    if (c->samples.count >= KI_AI_FRAME_SAMPLES || c->elapsed + delay > UINT32_MAX) {
        c->failed = true;
        return;
    }
    unsigned t = c->elapsed + delay;
    if (c->samples.count && t <= c->samples.offsets[c->samples.count - 1]) {
        c->failed = true;
        return;
    }
    c->samples.offsets[c->samples.count] = t;
    c->samples.damage[c->samples.count++] = damage;
}

static unsigned clock_character_selector(KiClockCost *c, unsigned character, unsigned selector,
                                         bool *found) {
    KiAudioRange r = ki_audio_ranges[character];
    for (unsigned i = 0; i < r.count; i++) {
        if (ki_audio_entries[r.start + i].selector == selector) {
            if (found) {
                *found = true;
            }
            return 10 * i;
        }
    }
    if (!found) {
        c->failed = true;
        return 0;
    }
    *found = false;
    return 10 * r.count;
}

/* The remaining time in a 50-cycle quantum controls the first poll.
 * Keep the observed range of each caller separate. */
static unsigned clock_poll_retry(KiClockCost *c, uint64_t first, uint64_t second, unsigned limit) {
    uint64_t exit = first + 10249;
    if (c->elapsed >= 1695456u || second <= exit || second - exit > limit) {
        c->failed = true;
        return 0;
    }
    /* First ten-cycle boundary 36..45 cycles after 3F5C. */
    unsigned phase = 36 + (10 - (exit + 36) % 10) % 10;
    /* A poll exactly on the boundary reads zero, not a fresh quantum. */
    unsigned remaining = (phase + 50 - (second - exit) % 50) % 50;
    return remaining <= 6;
}

static unsigned clock_retry(KiClockCost *c, unsigned first, unsigned second) {
    return clock_poll_retry(c, c->base + first, c->base + second, 599);
}

/* 3E54 masks Compare through 3F58. Only a deadline strictly
 * inside the masked interval qualifies for an exact service on return. */
static void clock_sound_service(KiClockCost *c, unsigned offset) {
    if (!c->timer || c->samples.serviced_sound || c->samples.serviced_contact) {
        return;
    }
    uint64_t start = c->base + offset;
    uint64_t lo = c->timer->earliest + 2 * 0xcb735u;
    uint64_t hi = c->timer->latest + 2 * 0xcb735u;
    if (lo > start + 320 && hi < start + 10000) {
        c->samples.serviced_sound = offset;
        c->elapsed += 291 + 11 * (c->timer->tick == 58);
    }
}

static unsigned clock_idle_extra(unsigned character) {
    switch (character) {
    case KI_CHARACTER_CINDER:
        return 32;
    case KI_CHARACTER_GLACIUS:
    case KI_CHARACTER_ORCHID:
    case KI_CHARACTER_FULGORE:
        return 17;
    default:
        return 0;
    }
}

static void clock_combat_known(KiClockCost *c, unsigned p, const KiClockFighter *f, bool idle) {
    static const unsigned char fixed[85] = {
        [1] = 17,  [4] = 59,  [6] = 16,  [7] = 16,  [10] = 19, [12] = 17, [14] = 16,
        [18] = 17, [33] = 15, [34] = 14, [37] = 16,
        [41] = 28, [42] = 23, [55] = 18, [54] = 18, [61] = 84, [62] = 70, [78] = 16,
    };
    if (f->n > sizeof f->ops / sizeof f->ops[0]) {
        c->failed = true;
        return;
    }
    if ((f->script.timer >= 256) != (f->n == 0)) {
        c->failed = true;
        return;
    }
    unsigned sounds[2], count = 0;
    c->elapsed += f->n ? 11 : 9;
    for (unsigned i = 0; i < f->n; i++) {
        const KiClockOp *op = &f->ops[i];
        bool last = i + 1 == f->n;
        unsigned code = op->code, arg = op->x + 256 * op->y;
        if (op->x > 255 || op->y > 255) {
            c->failed = true;
            return;
        }
        if (op->frame) {
            c->elapsed += 48 + 3 * !last;
            continue;
        }
        switch (code) {
        case 0:
            /* 66B8 checks the victim only while the result timer runs.
             * A match jumps to 67E0 before the metadata or idle paths. */
            if (last && !idle && (op->extra & 4)) {
                c->elapsed += 25;
                break;
            }
            c->elapsed += 5 * !!(op->extra & 2);
            if (last && !idle && (op->flags & 16) && (op->extra & 1)) {
                c->elapsed += 26;
                break;
            }
            if (!idle || !last) {
                c->failed = true;
                return;
            }
            c->elapsed += 51 + 4 * !!(op->flags & 16);
            clock_draw(c, 0, false);
            c->elapsed += 69 + clock_idle_extra(f->character);
            break;
        case 3:
            if (!p || !last) {
                c->failed = true;
                return;
            }
            if (f->ops[0].code == 12 || (i > 1 && f->ops[0].code == 34 && f->ops[1].code == 12)) {
                unsigned id = ki_character_original(f->character);
                c->elapsed += (f->script.down ? 57 : 54) + (id == 7 ? 2 : 0);
            } else {
                c->elapsed += 40;
            }
            break;
        case 8:
            if (op->x >= 255) {
                c->failed = true;
                return;
            }
            c->elapsed += 64 + (15 + !!op->height) * op->extra;
            break;
        case 11:
            if (op->height <= (int)op->y * 256 && op->vy >= 0) {
                c->failed = true;
                return;
            }
            c->elapsed += 20 + 5 * (op->height <= (int)op->y * 256);
            break;
        case 16:
            /* 6314 skips the 32-slot insertion if already ordered. */
            c->elapsed += !op->x ? 15 : 35 + 2 * (op->x >= 10) + 331 * op->extra;
            break;
        case 17:
            c->elapsed += 40 - 2 * op->extra;
            break;
        case 21:
            if (op->extra >= 29) {
                c->failed = true;
                return;
            }
            c->elapsed += 236 + 6 * op->extra;
            break;
        case 22:
            c->elapsed += op->extra ? op->extra : 44;
            break;
        case 35:
            if (!p || op->x >= 128) {
                c->failed = true;
                return;
            }
            c->elapsed += 46;
            break;
        case 43:
            c->elapsed += op->x == 0xdc ? 30 : 23;
            break;
        case 58:
            c->elapsed += 22 + (op->extra == op->y);
            break;
        case 59:
            c->elapsed += 20 + !!(op->flags & 192);
            break;
        case 60:
            clock_draw(c, 22, false);
            c->elapsed += 54 + 4 * (op->x < 11) + op->extra;
            break;
        case 84:
            if (last) {
                c->failed = true;
                return;
            }
            c->elapsed += op->height > (int)op->y * 256 ? 18
                          : op->vy <= 0                 ? 21
                          : !op->extra                  ? 24
                                                        : 31 + 2 * !p + 13 * (op->extra == 2);
            break;
        case 23:
            c->elapsed += 29 + op->extra;
            break;
        case 24:
            c->elapsed += 19 + !!(op->flags & 128);
            break;
        case 25:
            if (!op->life) {
                c->failed = true;
                return;
            }
            c->elapsed += 23;
            if (op->danger >= 300) {
                clock_draw(c, 17, false);
                c->elapsed += 47 + 15 * op->extra;
            }
            break;
        case 44:
        case 48: {
            unsigned side = p ^ (code == 48);
            c->elapsed +=
                (code == 44 ? 42 : 38) +
                clock_character_selector(c, code == 44 ? f->character : f->opponent, arg, NULL);
            clock_draw(c, 0, false);
            if (count >= 2) {
                c->failed = true;
                return;
            }
            sounds[count++] = c->elapsed + 57 + side;
            c->elapsed += 10311 + side;
            /* 7684 and 76BC share the masked transfer at 3E54.
             * A pending Compare runs on return, before the second
             * selector draw and its device poll. */
            if (count == 1 && !c->prior_sound) {
                clock_sound_service(c, sounds[0]);
            }
            break;
        }
        case 45:
            if (arg >= 4000 && op->extra) {
                c->elapsed += 27;
                break;
            }
            c->elapsed += 24 + 4 * (arg >= 4000);
            if (count >= 2) {
                c->failed = true;
                return;
            }
            sounds[count++] = c->elapsed;
            c->elapsed += 10254;
            break;
        case 51:
            if (count || arg != 65 || p) {
                c->failed = true;
                return;
            }
            sounds[count++] = c->elapsed + 27;
            sounds[count++] = c->elapsed + 10291;
            c->elapsed += 20548;
            break;
        case 49:
        case 50:
            /* 77A0..77E8. Danger bypasses +8F. Outside danger,
             * the second bar bypasses the life test and redirect. */
            c->elapsed += 20 + 2 * (op->extra == 2) + 3 * !op->extra;
            if (op->extra || !op->bar) {
                c->elapsed += 3 + 2 * !op->life;
            }
            break;
        case 57:
            c->elapsed += 25 + 6 * !!op->x;
            break;
        case 77:
            c->elapsed += 31 + !p;
            break;
        default:
            if (code >= sizeof fixed || !fixed[code]) {
                c->failed = true;
                return;
            }
            c->elapsed += fixed[code];
            break;
        }
    }
    c->elapsed += 7;
    if (count) {
        /* A second script can issue a command after processing a
         * queue. Use the same poll range as a subsequent impact. */
        if (c->prior_sound && c->base + sounds[0] - c->prior_sound <= 10249 + 12000) {
            c->elapsed += clock_poll_retry(c, c->prior_sound, c->base + sounds[0], 12000);
        }
        c->prior_sound = c->base + sounds[count - 1];
    }
    if (count == 2) {
        unsigned retry = clock_poll_retry(c, c->base + sounds[0], c->base + sounds[1], 1190);
        c->elapsed += retry;
        /* The second 7684/76BC transfer masks Compare independently.
         * Include the device poll before locating its return. */
        clock_sound_service(c, sounds[1] + retry);
    }
}

static void clock_combat(KiClockCost *c, unsigned p, const KiClockFighter *f) {
    clock_combat_known(c, p, f, f->idle != 0);
}

static void clock_idle_sample(KiClockCost *c, const KiClockFighter *f, unsigned idle) {
    c->elapsed += (idle == 3 || f->prior.animation == 5) ? 62 : 33;
    clock_draw(c, 0, false);
}

static void clock_motion(KiClockCost *c, unsigned p, const KiClockFighter *f) {
    const KiClockScript *s = &f->script;
    const KiClockPrior *old = &f->prior;
    unsigned anim = s->animation;
    if (anim == 4 || anim == 5) {
        if (!p) {
            c->failed = true;
            return;
        }
        if (anim == 4 && old->animation != 4) {
            c->elapsed += 11;
            if (f->character == KI_CHARACTER_JAGO) {
                /* Directional jumps pass opcode 24 before selector 105. */
                c->elapsed +=
                    19 * !!s->variant + 42 + clock_character_selector(c, f->character, 105, NULL);
                clock_draw(c, 0, false);
                c->prior_sound = c->base + c->elapsed + 58;
                c->elapsed += 10312 + 17;
            }
            c->elapsed += 31 + 17 + 55;
            if (f->character == KI_CHARACTER_CINDER) {
                c->elapsed += 29;
            }
            if (f->character == KI_CHARACTER_ORCHID) {
                c->elapsed += 15;
            }
        } else if (anim == 5 && f->landed && old->animation == 4 &&
                   s->index == 1u + f->short_landing) {
            c->elapsed += 16;
        } else if (old->animation == anim && old->remaining >= 256) {
            c->elapsed += 16;
        } else {
            unsigned reset =
                f->character == KI_CHARACTER_GLACIUS || f->character == KI_CHARACTER_SPINAL ? 2 : 3;
            c->elapsed += 66 + 16 * (anim == 5 && s->index == reset);
            if (anim == 4 && f->character == KI_CHARACTER_JAGO && old->index == 15) {
                c->elapsed += 16;
            }
            if (anim == 4 && f->character == KI_CHARACTER_SPINAL && s->index == 3) {
                c->elapsed += 17;
            }
        }
        return;
    }
    if (anim == 3 ||
        (old->animation == 3 && f->idle && old->group == 11 && old->frame == 1 && !s->down)) {
        if (!p) {
            c->failed = true;
            return;
        }
        if (old->animation != 3) {
            c->elapsed += 11 + 17 + 17 + 16 + 17 + 55;
            return;
        }
        c->elapsed += 11 + 146 * s->returning + 16 + 31;
        if (!s->down && old->group == 11 && old->frame == 1) {
            clock_draw(c, 63, false);
            c->elapsed += 63 + 76;
            return;
        }
        if (!s->down) {
            c->elapsed += old->group == 11 ? 46 : 54;
        } else if (old->group == 11 && old->frame < 5) {
            c->elapsed += 40;
        } else {
            c->elapsed += 53 + 2 * (old->frame != 5) + ((int64_t)old->phase + 48 >= 2560);
        }
        c->elapsed += 7;
        return;
    }
    if (f->idle) {
        clock_idle_sample(c, f, f->idle);
        c->elapsed += 76 + clock_idle_extra(f->character);
    } else {
        if (!s->on) {
            c->failed = true;
            return;
        }
        c->elapsed += s->animation_timer >= 256 ? 16 : 66;
    }
}

/* 354C calls the landing script before the queue test. All of these
 * P2 scripts reach a timed pose after the guard and sound selectors. */
static void clock_landing(KiClockCost *c, unsigned p, const KiClockFighter *f) {
    unsigned id = f->character;
    if (p && id == KI_CHARACTER_SABREWULF && (f->air_flags & 192) == 64 &&
        !f->short_landing) {
        /* Opcode 24 falls through. Opcode 42 takes 7600..760C,
         * replacing the cursor and skipping the landing sound.
         * The guarded script takes 361 cycles to the 67E4 test. */
        c->elapsed += 11 + 19 + 27 + 361 + 7;
        return;
    }
    if (!p || id >= KI_CHARACTER_EYEDOL || (f->air_flags & 192) == 64) {
        c->failed = true;
        return;
    }
    bool connected = (f->air_flags & 128) && id != KI_CHARACTER_CINDER;
    c->elapsed += 11; /* 6670 to first dispatch */
    if (id != KI_CHARACTER_CINDER) {
        if (id == KI_CHARACTER_THUNDER) {
            c->elapsed += 17; /* Clear F9. */
        }
        if (id == KI_CHARACTER_FULGORE) {
            c->elapsed += 17 + 15; /* Set group, then opcode 33. */
        }
        c->elapsed += 19 + connected; /* Opcode 24 */
        if (id != KI_CHARACTER_SABREWULF || !connected) {
            c->elapsed += 23; /* Opcode 42 */
        }
    }
    if (!connected) {
        c->elapsed += 42 + clock_character_selector(c, id, 106, NULL);
        clock_draw(c, 0, false);
        uint64_t sound = c->base + c->elapsed + 58;
        if (c->prior_sound) {
            c->elapsed += clock_poll_retry(c, c->prior_sound, sound, 1190);
        }
        c->prior_sound = sound;
        c->elapsed += 10312;
    }
    /* 067E4 underflows on the first one-unit pose at 320. The next
     * timed pose is part of this call, before 03554 tests the queue. */
    c->elapsed += 51 * f->short_landing;
    /* Indexed stores (17 each), mask setup, facing and frame return. */
    c->elapsed += (id == KI_CHARACTER_CINDER ? 9 : 11) * 17 + 28 + 16 + 31 + 55;
    if (id != KI_CHARACTER_COMBO && id != KI_CHARACTER_SPINAL) {
        c->elapsed += 18;
    }
    if (id == KI_CHARACTER_CINDER || id == KI_CHARACTER_ORCHID) {
        c->elapsed += 15;
    }
    if (id == KI_CHARACTER_FULGORE || id == KI_CHARACTER_RIPTOR || id == KI_CHARACTER_SABREWULF) {
        c->elapsed += 16;
    }
    if (id == KI_CHARACTER_THUNDER || id == KI_CHARACTER_SABREWULF) {
        c->elapsed += 14;
    }
}

static void clock_before_queue(KiClockCost *c, unsigned p, const KiClockFighter *f) {
    if (f->reaction_sample) {
        clock_draw(c, f->reaction_sample, false);
    }
    if (f->jump_sample) {
        clock_draw(c, f->jump_sample, false);
    }
    c->elapsed += f->admit + f->before_land;
    if (f->landed) {
        clock_landing(c, p, f);
    }
}

/* 3554 through the call to 6670. A redirect jumps to 384C. */
static void clock_dispatch(KiClockCost *c, const KiClockFighter *f) {
    c->elapsed += f->after_land + f->match;
    if (f->action_draw) {
        clock_draw(c, f->action_draw, false);
    }
    c->elapsed += f->action + 2;
}

/* 6670 through the return to 3854. */
static void clock_script(KiClockCost *c, unsigned p, const KiClockFighter *f) {
    /* After the landing update a new combat script can own the 6670
     * timer while the animation still says landing. */
    if (f->script.active &&
        (f->n || (!f->landed && f->script.timer >= 256) || f->script.animation != 5)) {
        clock_combat(c, p, f);
    } else {
        clock_motion(c, p, f);
    }
}

/* From 3C28 to 2088 for the non-orbiting fighters. */
static void clock_ambient(KiClockCost *c, const KiClockFighter *f) {
    if (f->ambient) {
        unsigned at = f->ambient;
        bool frost = f->character == KI_CHARACTER_GLACIUS;
        if (f->ambient_draws != (frost ? 5u : 4u)) {
            c->failed = true;
            return;
        }
        clock_draw(c, at, false);
        clock_draw(c, at + (frost ? 22 : 28), false);
        clock_draw(c, at + (frost ? 45 + f->frost_branch : 57), false);
        clock_draw(c, at + (frost ? 76 + f->frost_branch : 79), false);
        if (frost) {
            clock_draw(c, at + 101 + f->frost_branch, false);
        }
    }
    c->elapsed += f->tail - f->motion;
}

static void clock_fighter_pass(KiClockCost *c, const KiClockWork *w, bool extra, bool prefix,
                               unsigned idle) {
    /* The second 13C0 pass calls C020 before entering the actor loop. */
    c->elapsed += 33 + 51 * extra;
    bool frozen = w->fighters[0].frozen != 0;
    for (unsigned p = 0; p < 2; p++) {
        const KiClockFighter *f = &w->fighters[p];
        if (frozen != (f->frozen != 0)) {
            c->failed = true;
            return;
        }
        if (frozen) {
            c->elapsed += f->frozen;
            continue;
        }
        bool trail = p && f->character == KI_CHARACTER_SABREWULF;
        bool current = prefix && w->player == p;
        if (!f->admit || (!f->movement && !current) || (!f->tail && !current)) {
            c->failed = true;
            return;
        }
        if (f->landed && f->prior.animation != KI_ANIM_JUMP && !f->landing_recorded) {
            c->failed = true;
            return;
        }
        /* A service during ATA polling can overlap a sector read.
         * Only use the uninterrupted cost before the first deadline. */
        if (f->victory_read && c->timer &&
            c->base + c->elapsed + f->admit >= c->timer->earliest + 2 * 0xcb735u) {
            c->failed = true;
            return;
        }
        /* The LUI and LBU at 3100 form a pair ending at 3108. */
        if (f->result_load && !prefix && !extra && !c->prior_sound && c->timer &&
            c->timer->earliest == c->timer->latest) {
            uint64_t due = c->timer->earliest + 2 * 0xcb735u;
            uint64_t load = c->base + c->elapsed + f->result_load;
            if (due >= load && due < load + 2) {
                c->work_sample = clock_service(c->base, load + 31, load + 31);
            }
        }
        clock_before_queue(c, p, f);
        clock_dispatch(c, f);
        if (current && f->n && !f->tail) {
            /* Opcodes are observed before their draws. Treat a terminal
             * opcode as an idle entry until the complete pass checks it. */
            clock_combat_known(c, p, f, true);
            return;
        }
        if (current && idle) {
            clock_idle_sample(c, f, idle);
            return;
        }
        clock_script(c, p, f);
        if (!p && !prefix && !extra && f->character == KI_CHARACTER_COMBO &&
            f->motion == 57 && !c->prior_sound && c->timer &&
            c->timer->earliest == c->timer->latest) {
            /* Standing with no priority switch, the second input
             * load at 39C0 completes 21 cycles before 3BE4. */
            uint64_t pair = c->base + c->elapsed + 36;
            uint64_t due = c->timer->earliest + 2 * 0xcb735u;
            if (due + 2 >= pair && due < pair) {
                c->work_sample = clock_service(c->base, pair + 29, pair + 29);
            }
        }
        c->elapsed += f->motion;
        clock_ambient(c, f);
        if (trail) {
            clock_draw(c, 0, false);
            if (w->allocation) {
                clock_draw(c, w->allocation, false);
            }
            if (current) {
                return;
            }
            c->elapsed += w->trail;
        }
        if (!prefix && !extra && c->timer && !c->prior_sound && f->face &&
            c->timer->earliest == c->timer->latest) {
            /* 6229 set skips five instructions before the camera
             * load at 20EC. 21C0 follows the separation call. */
            uint64_t due = c->timer->earliest + 2 * 0xcb735u;
            uint64_t start = c->base + c->elapsed, face = start + f->movement - f->face;
            if (due >= start + 17 && due < start + 21) {
                c->work_sample = clock_service(c->base, start + 50, start + 50);
            }
            if (due >= face - 3 && due < face) {
                c->work_sample = clock_service(c->base, face + 29, face + 29);
            }
        }
        c->elapsed += f->movement + 5;
    }
}

static void clock_fighters(KiClockCost *c, const KiClockWork *w, bool extra) {
    clock_fighter_pass(c, w, extra, false, 0);
}

static void clock_spread_draws(KiClockCost *c) {
    for (unsigned j = 0; j < 3; j++) {
        clock_draw(c, 19 + 22 * j, false);
    }
}

static void clock_effect_slot(KiClockCost *c, const KiClockWork *w, unsigned slot) {
    if (slot == w->burst.slot) {
        if (w->burst.count != w->burst.cursor) {
            c->failed = true;
            return;
        }
        for (unsigned j = 0; j < w->burst.count; j++) {
            clock_draw(c, w->burst.offsets[j], false);
        }
    }
    if (w->spread & (1u << slot)) {
        clock_spread_draws(c);
    }
    if (!w->slot[slot]) {
        c->failed = true;
        return;
    }
    if (slot >= 6 && slot <= 8 && w->orbit_load[slot - 6] && c->timer && !c->prior_sound &&
        c->timer->earliest == c->timer->latest) {
        /* The multiply and load finish at 84C0. 405 cycles later
         * the second target limit branch returns through 53EC. */
        uint64_t load = c->base + c->elapsed + w->orbit_load[slot - 6];
        uint64_t due = c->timer->earliest + 2 * 0xcb735u;
        if (due + 4 >= load && due < load) {
            c->work_sample = clock_service(c->base, load + 29, load + 29);
        } else if (due >= load + 402 && due < load + 405) {
            c->work_sample = clock_service(c->base, load + 434, load + 434);
        }
    }
    if (slot >= 2 && slot < 6 && w->front_start[slot - 2] && c->timer &&
        c->timer->earliest == c->timer->latest) {
        /* 6350 inserts at the front without advancing the input.
         * Each later entry takes nine cycles. Skipping the old
         * position at 6340 adds a four-cycle load and branch. */
        uint64_t first = c->base + c->elapsed + w->front_start[slot - 2] + 11;
        uint64_t due = c->timer->earliest + 2 * 0xcb735u;
        if (due >= first && due < first + 31 * 9 + 4 &&
            (!c->prior_sound || due >= c->prior_sound + 10249)) {
            uint64_t remove = first + 9 * w->front_remove[slot - 2];
            if (due < remove || due >= remove + 4) {
                unsigned phase = (due - first - 4 * (due >= remove)) % 9;
                unsigned lag = 30 + (!phase ? 0 : phase < 6 ? 5 - phase : 8 - phase);
                c->work_sample = clock_service(c->base, due + lag, due + lag);
            }
        }
    }
    if ((w->stopped_trails & (1u << slot)) && c->timer && !c->prior_sound) {
        /* Dispatch to 04D90 takes ten cycles. The call, zero
         * impulse and speed tests and return take ten more.
         * A deadline on the following load resumes at 04D9C. */
        uint64_t load = c->base + c->elapsed + 20;
        if (c->timer->earliest == c->timer->latest) {
            uint64_t due = c->timer->earliest + 2 * 0xcb735u;
            if (due == load) {
                c->work_sample = clock_service(c->base, load + 30, load + 30);
            } else if (w->slot[slot] == 129 && due >= load + 28 && due < load + 31) {
                /* The short grounded 842C return resumes at 04DDC. */
                c->work_sample = clock_service(c->base, load + 60, load + 60);
            }
        }
    }
    if (slot >= 6 && slot <= 8 && w->orbit_skip[slot - 6] && c->timer && !c->prior_sound &&
        c->timer->earliest == c->timer->latest) {
        /* 51B8 loads the owner's flag before the branch at 51BC.
         * Both this and the priority reload at 6338 take one cycle. */
        uint64_t first = c->base + c->elapsed, due = c->timer->earliest + 2 * 0xcb735u;
        unsigned skip = w->orbit_skip[slot - 6];
        /* Before the removal the ordinary nine-cycle 6338 copy
         * repeats. Skip back over the extra four cycles at removal. */
        if (skip > 1 && w->scan[slot]) {
            uint64_t stop = first + skip - 4;
            uint64_t start = stop - 9 * w->scan[slot];
            if (due >= start && due < stop) {
                unsigned phase = (due - start) % 9;
                unsigned lag = 30 + (!phase ? 0 : phase < 6 ? 5 - phase : 8 - phase);
                c->work_sample = clock_service(c->base, due + lag, due + lag);
            }
        }
        if (due == first + 61 || (skip > 1 && due == first + skip)) {
            c->work_sample = clock_service(c->base, due + 30, due + 30);
        }
    }
    bool far_orbit = slot >= 6 && slot <= 8 && w->orbit_skip[slot - 6] > 1;
    if (!far_orbit && w->scan[slot] && c->timer && !c->prior_sound) {
        /* 4434..4474 selects position 28. After dispatch and
         * 6314 setup, 6338 loads the byte, 634C branches to
         * the 6358 store loop, then 6360 advances the cursor. */
        /* The short 04F0C variant reaches the load eleven cycles earlier. */
        unsigned start = slot < 6 && w->slot[slot] == 367 ? 25 : 36;
        uint64_t first = c->base + c->elapsed + start;
        uint64_t hi = c->timer->latest + 2 * 0xcb735u;
        if (hi >= first && hi < first + 9 * w->scan[slot]) {
            unsigned phase = (hi - first) % 9;
            unsigned lag = 30 + (!phase ? 0 : phase < 6 ? 5 - phase : 8 - phase);
            uint64_t lo = c->timer->earliest + 2 * 0xcb735u;
            c->work_sample = clock_service(c->base, lo + 30, hi + lag);
        }
    }
    /* 21DC reports the start of the final slot increment. */
    c->elapsed += w->slot[slot];
    if (slot == 31) {
        if (c->elapsed < 5) {
            c->failed = true;
            return;
        }
        c->elapsed -= 5;
    }
}

/* 1094..10EC and 21E8..2204 scan the 200 inactive records. The load,
 * test branch and loop branch end after one, three and six cycles. */
static unsigned castle_scan_delay(unsigned offset) {
    unsigned phase = offset % 6;
    return 30 + (!phase ? 0 : phase < 3 ? 2 - phase : 5 - phase);
}

static void clock_actors(KiClockCost *c, const KiClockWork *w) {
    clock_fighters(c, w, false);
    if (c->failed) {
        return;
    }
    for (unsigned slot = 2; slot < 32; slot++) {
        clock_effect_slot(c, w, slot);
        if (c->failed) {
            return;
        }
    }
    /* Only project an exact entry. Moving one endpoint of an
     * interval to another instruction group can lose the tighter
     * bound in the later colour decoder. */
    if (c->timer && c->timer->earliest == c->timer->latest && !w->particles && !c->prior_sound) {
        /* 21DC to 2208 is 1205 cycles on the empty path.
         * Back up over the final three cycles and 199 full rows.
         * The first load can share work with the preceding slot. */
        uint64_t first = c->base + c->elapsed + 1205 - 3 - 199 * 6;
        uint64_t due = c->timer->earliest + 2 * 0xcb735u;
        if (due >= first && due < first + 199 * 6) {
            uint64_t sample = due + castle_scan_delay(due - first);
            c->work_sample = clock_service(c->base, sample, sample);
        }
    }
    c->elapsed += 1229 + w->particles + w->turn + w->world;
}

/* 9140 does the divisions before rejecting disjoint bounding boxes.
 * A zero denominator returns the original signed DIV quotient. */
static int64_t clock_div(int64_t n, int64_t d) {
    return d ? n / d : n >= 0 ? -1 : 1;
}

typedef struct {
    int64_t x, y, u, v, m, b;
} KiClockEdge;

static KiClockEdge clock_edge(const int *poly, unsigned i) {
    unsigned j = (i + 1) % 4;
    int64_t x = poly[2 * i], y = poly[2 * i + 1], u = poly[2 * j], v = poly[2 * j + 1];
    return (KiClockEdge){
        x, y, u, v, clock_div((y - v) * 256, x - u), clock_div(x * v - y * u, x - u)};
}

static bool clock_cross(KiClockCost *c, KiClockEdge a, KiClockEdge b) {
    int64_t x = clock_div((a.b - b.b) * 256, b.m - a.m);
    int64_t ax = a.x < a.u ? a.x : a.u, bx = a.x < a.u ? a.u : a.x;
    int64_t ay = a.y < a.v ? a.y : a.v, by = a.y < a.v ? a.v : a.y;
    int64_t cx = b.x < b.u ? b.x : b.u, dx = b.x < b.u ? b.u : b.x;
    int64_t cy = b.y < b.v ? b.y : b.v, dy = b.y < b.v ? b.v : b.y;
    c->elapsed += 44 + 2 * (b.v < b.y);
    if (dy < ay) {
        return false;
    }
    c->elapsed += 2;
    if (by < cy) {
        return false;
    }
    c->elapsed += 8 + 3 * (b.u < b.x);
    if (bx < cx) {
        return false;
    }
    c->elapsed += 2;
    if (dx < ax) {
        return false;
    }
    c->elapsed += 9 + (cx < ax) + (bx < dx);
    if (x < ax || x < cx) {
        return false;
    }
    if (x > bx || x > dx) {
        c->elapsed += 2;
        return false;
    }
    c->elapsed -= 4;
    return true;
}

static unsigned clock_allocate(KiClockCost *c, unsigned *mask) {
    /* Slot 2 is the first candidate. Reusing overflow slot 31 is
     * outside this profile. */
    unsigned i = 0;
    while (i < 29 && (*mask & (1u << i))) {
        ++i;
    }
    if (i >= 29) {
        c->failed = true;
        return 0;
    }
    *mask |= 1u << i;
    return 6 * i;
}

static void clock_impact(KiClockCost *c, KiClockImpact h) {
    if (!h.hits || h.hits > 7) {
        c->failed = true;
        return;
    }
    c->elapsed += 43 + h.fall;
    /* Polygon intersection contains long pairs of signed divides. If
     * Compare is certain to precede the damage draw, include the service
     * in every subsequent sample and in both sound device phases. */
    if (c->timer && !c->prior_sound && c->samples.count) {
        uint64_t lo = c->timer->earliest + 2 * 0xcb735u;
        uint64_t hi = c->timer->latest + 2 * 0xcb735u;
        uint64_t last = c->base + c->samples.offsets[c->samples.count - 1];
        if (lo > last + 320 && hi + KI_AI_CONTACT_FOREGROUND < c->base + c->elapsed + 16) {
            c->samples.serviced_contact = c->samples.count + 1;
            c->elapsed += 291 + 11 * (c->timer->tick == 58);
        }
    }
    if (h.protected_hit) {
        /* 095CC..09668 builds the guard. 09744 still samples Count,
         * 09834 jumps directly to 09F34 and A538 skips the flash. */
        clock_draw(c, 3 + 3 + 63 + 6, true);
        c->elapsed += 3 + 3 + 76 + 33 + 72 + 7 + 18;
        clock_draw(c, 0, false);
        /* A674 returns immediately for selector zero. Only A69C
         * issues a command. A6B0 then bypasses score processing. */
        c->elapsed += 12 + 12 + 22 +
                      clock_character_selector(c, h.attacker_character, h.attacker, NULL);
        clock_draw(c, 0, false);
        unsigned sound = c->elapsed + 58;
        if (c->prior_sound && c->base + sound - c->prior_sound <= 10249 + 12000) {
            sound += clock_poll_retry(c, c->prior_sound, c->base + sound, 12000);
        }
        c->elapsed = sound + 10249 + 2 + 200;
        clock_sound_service(c, sound);
        return;
    }
    clock_draw(c, 16, true);
    c->elapsed += 3 + 7 + 76 + 36 - 4 * h.previous + h.hold_count;
    c->elapsed += 48 + 4 * h.skip + 8 * h.clear - 2 * h.retain;
    c->elapsed += 14 + 41 + 18 + h.scale_cost + 20 + (h.finish ? 13 : 27) + 9 + 12;
    if (!h.projectile && h.attacker_character == KI_CHARACTER_EYEDOL) {
        c->elapsed += 3;
    }
    if (h.projectile) {
        if (h.attacker_character != KI_CHARACTER_FULGORE &&
            h.attacker_character != KI_CHARACTER_SABREWULF) {
            c->failed = true;
            return;
        }
        c->elapsed += h.attacker_character == KI_CHARACTER_FULGORE ? 25 : 38;
    } else {
        c->elapsed += 11 + 5 * h.underflow;
    }
    if (h.knockdown) {
        if ((h.hits != 1 && !h.stunned) || !h.launch) {
            c->failed = true;
            return;
        }
        /* 09E98 branches straight to 09ED0 at stun 101. Otherwise
         * the first-contact danger test runs eleven more cycles. */
        c->elapsed += (h.stunned ? 3 : 14) + 7 + 60 + 16;
    } else {
        c->elapsed += h.hits == 1 ? 12 : 8;
    }
    c->elapsed += (h.velocity ? ((int8_t)h.velocity < 5 ? 18 : 11) : 10) + 9 + 5;
    c->elapsed += h.projectile ? 16u + 30u * h.projectile_status
                               : 41 + h.axis + h.negative + 3 * h.forward + h.recoil + 5 * h.lift;
    if (h.spread) {
        c->elapsed += 298 + clock_allocate(c, &h.occupied);
    }
    c->elapsed += 8;
    if (h.flash) {
        c->elapsed += 252 + clock_allocate(c, &h.occupied) + 3 * h.shake;
    } else {
        c->elapsed += 2;
    }
    if (!h.projectile) {
        c->elapsed += 18;
        clock_draw(c, 0, false);
    }
    c->elapsed += (h.projectile ? 9 : 12) + 22 +
                  clock_character_selector(c, h.victim_character, h.victim, NULL);
    clock_draw(c, 0, false);
    unsigned first = c->elapsed + 57;
    if (c->prior_sound && c->base + first - c->prior_sound <= 10249 + 12000) {
        c->elapsed += clock_poll_retry(c, c->prior_sound, c->base + first, 12000);
    }
    c->elapsed += 57 + 10249 + 2 + 6 + 2 * h.projectile;
    /* 3E54 masks interrupts until 3F58. If the entire deadline
     * window lies inside the first command, the handler runs before
     * A67C and shifts both the next draw and the second device poll. */
    clock_sound_service(c, first);
    bool found;
    unsigned lookup = clock_character_selector(c, h.attacker_character, h.attacker, &found);
    if (found) {
        c->elapsed += 22 + lookup;
        clock_draw(c, 0, false);
        unsigned second = c->elapsed + 58;
        c->elapsed += 58 + 10249 + 2 + clock_retry(c, first, second);
        /* A69C masks Compare separately from A674. If the entire
         * deadline window is inside this second transfer, the
         * service follows the last damage draw and precedes A6A4. */
        clock_sound_service(c, second);
    } else {
        if (!h.projectile) {
            c->failed = true;
            return;
        }
        c->elapsed += 16 + lookup;
    }
    c->elapsed += 217 + (h.hits < 2) + (h.hits >= 4 ? 4 + 2 * h.bonus : 0);
}

static void clock_contact(KiClockCost *c, const KiClockContact *hit) {
    if (!hit->life || hit->protected_target) {
        if (hit->vertices || hit->impact.hits) {
            c->failed = true;
            return;
        }
        /* 8CE4..8D18 still ages a live slot. Protection at 8D30
         * bypasses expiry and geometry. The credited fighter exits
         * at 8D1C or 8D24 according to ownership. */
        if (!hit->life && c->timer && !c->prior_sound) {
            /* The first 8CD8 load shares setup work. Each of the
             * remaining 31 empty slots tests life and loops at 8FBC. */
            uint64_t first = c->base + c->elapsed + 15;
            uint64_t lo = c->timer->earliest + 2 * 0xcb735u;
            uint64_t hi = c->timer->latest + 2 * 0xcb735u;
            if (lo >= first && hi < first + 31 * 6) {
                c->work_sample = clock_service(c->base, lo + castle_scan_delay(lo - first),
                                               hi + castle_scan_delay(hi - first));
            }
        }
        c->elapsed += 205;
        if (hit->life) {
            if (!hit->owner || hit->owner > 6) {
                c->failed = true;
                return;
            }
            c->elapsed += 14 - (hit->life == 240) + 7 + 3 + (hit->owner == 1 ? 2 : 4) + 3;
        }
        return;
    }
    if (!hit->owner || hit->owner > 6) {
        c->failed = true;
        return;
    }
    c->elapsed += 36 - (hit->life == 240) + 19 * (hit->life == 1);
    if (hit->vertices) {
        if (hit->vertices != 16) {
            c->failed = true;
            return;
        }
        for (unsigned i = 0; i < 16; ++i) {
            if (hit->polygons[i] < INT16_MIN || hit->polygons[i] > INT16_MAX) {
                c->failed = true;
                return;
            }
        }
        c->elapsed += 35 + 2 * (hit->orient < 0) + 97 + 4 * (hit->orient != hit->defender_facing) +
                      7 + 5 + 404;
        for (unsigned i = 0; i < 4; i++) {
            KiClockEdge a = clock_edge(hit->polygons, i);
            c->elapsed += 23 + 2 * (hit->orient != hit->facing) + 2 * (i == 3);
            for (unsigned j = 0; j < 4; j++) {
                c->elapsed += j ? 7 : 100 + 3 * (a.u < a.x) + 3 * (a.v < a.y);
                /* On the first edge, 90B4..9108 retires the two DIVs
                 * together. For the descending X and Y case the 910C
                 * boundary precedes the first crossing by 14 cycles.
                 * Qualify only deadlines wholly inside that group. */
                if (!i && !j && c->timer && !c->prior_sound && a.u < a.x && a.v < a.y) {
                    const unsigned period = 2 * 0xcb735u;
                    uint64_t boundary = c->base + c->elapsed - 14;
                    if (c->timer->earliest + period + 86 > boundary &&
                        c->timer->latest + period < boundary) {
                        c->work_sample = clock_service(c->base, boundary + 30, boundary + 30);
                    }
                }
                if (clock_cross(c, a, clock_edge(hit->polygons + 8, j))) {
                    if (hit->reject) {
                        /* A720 resumes the inner walk without reloading
                         * the attack edge. 9218 replaces T4 with a signed
                         * actor pointer, below every polygon coordinate.
                         * 9224 loads A3. The longer path also overwrites
                         * T5, T6 and A2 before 9360 rejects the class. */
                        a.u = a.u > a.x ? a.u : a.x;
                        a.x = INT32_MIN;
                        a.b = hit->reject - 1;
                        if (a.b) {
                            a.v = a.y > a.v ? a.y : a.v;
                            a.y = hit->priority;
                            if (a.y > a.v) {
                                c->failed = true;
                                return;
                            }
                            a.u = 0;
                            a.m = 16 * j;
                            c->elapsed += 50 - 2 * hit->unequal;
                        } else {
                            c->elapsed += 26;
                        }
                        continue;
                    }
                    if (!hit->allowed) {
                        c->failed = true;
                        return;
                    }
                    c->elapsed += 48 - 2 * hit->unequal + (hit->owner != 1 ? 29 : 7);
                    clock_impact(c, hit->impact);
                    return;
                }
            }
        }
        c->elapsed += 8;
    } else {
        c->elapsed += 24;
    }
    if (hit->impact.hits) {
        c->failed = true;
        return;
    }
    c->elapsed += 3 + (hit->owner == 1 ? 2 : 4) + 196;
}

static inline bool clock_active_pair(const KiGame *game) {
    if (!game || game->combat.cpu_mask != 2 ||
        game->simulation.fighters[0].character != KI_CHARACTER_COMBO) {
        return false;
    }
    unsigned stage = game->simulation.stage, cpu = game->simulation.fighters[1].character;
    return (stage == KI1_STAGE_CANYON && cpu == KI_CHARACTER_THUNDER) ||
           (stage == KI1_STAGE_COLISEUM && cpu == KI_CHARACTER_EYEDOL) ||
           (stage == KI1_STAGE_CASTLE_INTERIOR && cpu == KI_CHARACTER_SABREWULF) ||
           (stage == KI1_STAGE_TIGER_SHRINE && cpu == KI_CHARACTER_JAGO) ||
           (stage == KI1_STAGE_ALTAR && cpu == KI_CHARACTER_RIPTOR) ||
           (stage == KI1_STAGE_LAVA_BRIDGE && cpu == KI_CHARACTER_EYEDOL) ||
           (stage == KI1_STAGE_MOUNTAIN_TEMPLE && cpu == KI_CHARACTER_GLACIUS) ||
           (stage == KI1_STAGE_INDUSTRIAL_WAREHOUSE && cpu == KI_CHARACTER_FULGORE);
}

/* 1A0E4..1A1C0 projects each visible actor. The three initial
 * loads are followed by 18 and 30 cycle floating point groups, the
 * scale store and the branch. 26754 reads Count after dispatch. */
static uint64_t castle_projection_time(uint64_t start, uint64_t due) {
    unsigned phase = (due - start) % 56;
    unsigned end = phase < 3 ? phase + 1 : phase < 21 ? 21 : phase < 51 ? 51 :
                   phase < 53 ? 53 : 56;
    return due + end - phase + 29;
}

/* The accounting total includes 16 cycles after 1238. Accept only
 * a fully bounded interval inside one unmasked projection pass. */
static KiClockService castle_projection_sample(const KiClockCost *cost, const KiClockWork *work) {
    if (!cost->timer || work->order_cycles < 348 ||
        work->last_projected < 2 || work->last_projected >= 32 ||
        cost->elapsed < 960u + work->order_cycles) {
        return (KiClockService){0};
    }
    const unsigned period = 2 * 0xcb735u;
    uint64_t lo = cost->timer->earliest + period;
    uint64_t hi = cost->timer->latest + period;
    uint64_t end = cost->base + cost->elapsed - 16;
    if (cost->prior_sound && lo < cost->prior_sound + 10249) {
        return (KiClockService){0};
    }
    if (cost->prior_sound) {
        /* 0F70..0F7C has two pairs of address and load instructions.
         * Back up from 1024 over both divides. The full Castle path
         * runs the two FPU setup instructions after 0FF8. */
        unsigned actors = 2 + (work->order_cycles - 348) / 21;
        unsigned back = 944 + work->order_cycles + 251 + 56 * actors + 297 + 1197 +
                        32 * 8 + actors * 15 + 5 + 107;
        if (actors <= 32 && cost->elapsed >= back + 20 && lo + back + 2 >= end &&
            hi + back < end) {
            return clock_service(cost->base, end - back + 29, end - back + 29);
        }
        return (KiClockService){0};
    }
    /* The final moving effect falls through to 1220. Each unused
     * slot after that store takes the nine-cycle 1168..1228 path. */
    uint64_t store = end - 2 - 9 * (31 - work->last_projected);
    if (work->last_projected > 5 && lo + 4 >= store && hi < store) {
        return clock_service(cost->base, store + 29, store + 29);
    }
    /* The second camera transform reaches 1A034 before final ordering.
     * 1A018..1A030 ends at the store of the transformed X component. */
    uint64_t camera = end - 944 - work->order_cycles;
    /* The 19EB0 arithmetic group ends three cycles later at 19EBC. */
    if (lo + 44 >= camera && hi + 41 < camera) {
        return clock_service(cost->base, camera - 12, camera - 12);
    }
    /* The second transform visits 32 empty entries. Each depth
     * rejection at 1A13C takes the short 29-cycle path. The three
     * loads and first arithmetic group still end at 1A138. */
    /* The 19F44 prologue saves six registers in consecutive
     * stores before the second camera rotation. */
    if (lo == hi && lo + 225 == camera) {
        return clock_service(cost->base, lo + 30, lo + 30);
    }
    if (lo >= camera + 44 && hi < camera + 44 + 32 * 29) {
        unsigned phase = (lo - camera - 44) % 29;
        if (phase >= 3 && phase < 21 && hi - lo < 21 - phase) {
            uint64_t sample = lo + 21 - phase + 29;
            return clock_service(cost->base, sample, sample);
        }
    }
    if (lo + 7 >= camera && hi < camera) {
        return clock_service(cost->base, camera + 29, camera + 29);
    }
    /* The first pass covers both fighters and the occupied slots.
     * 1A1C4 returns 253 cycles before the second transform. The last
     * untaken branch shares two instructions with that epilogue. */
    unsigned count = 2 + (work->order_cycles - 348) / 21;
    /* A dense moving suffix copies one depth per 30 cycles.
     * The last 11C8 load starts 15 cycles before 1220. Following
     * empty slots each take nine, including the 1168 byte load. */
    if (lo == hi && work->last_projected >= 6 && count == work->last_projected + 1u &&
        lo + 16 <= store && store - lo <= 16 + 30u * (work->last_projected - 6) &&
        (store - lo - 16) % 30 == 0) {
        return clock_service(cost->base, lo + 30, lo + 30);
    }
    if (lo == hi && lo > store && lo < end && (end - lo) % 9 == 5) {
        return clock_service(cost->base, lo + 30, lo + 30);
    }
    if (count <= 32 && camera >= 251 + 56 * count) {
        uint64_t start = camera - 251 - 56 * count;
        /* 10F0 reaches the first transform loop 297 cycles later.
         * Its preceding scan falls through the last loop branch,
         * leaving 199 full iterations and the final load and test. */
        if (start >= 297 + 1197) {
            uint64_t scan = start - 297 - 1197;
            /* 1024 precedes this scan with 32 slots and five setup
             * instructions. Each occupied slot adds 15 cycles to
             * the eight-cycle test and advance. Bound only the dense
             * prefix whose occupancy follows from the last index. */
            if (count == work->last_projected + 1u && scan >= 32 * 8 + count * 15 + 5) {
                uint64_t first = scan - (32 * 8 + count * 15 + 5);
                if (hi >= first && hi < first + 23 * count && (hi - first) % 23 == 19) {
                    /* The component store at 1070 completes the
                     * group. No lower sample can precede due + 30. */
                    return clock_service(cost->base, lo + 30, hi + 30);
                }
            }
            if (lo >= scan && hi < scan + 1197) {
                return clock_service(cost->base, lo + castle_scan_delay(lo - scan),
                                     hi + castle_scan_delay(hi - scan));
            }
        }
        if (lo >= start && hi < camera - 253) {
            return clock_service(cost->base, castle_projection_time(start, lo),
                                 castle_projection_time(start, hi));
        }
    }
    return (KiClockService){0};
}

/* Accept only the qualified pairs with a single right-side CPU.
 * Callers record work in execution order and must reject unknown paths.
 * Scratch is discarded on failure. Never publish a partial sample list. */
static inline bool castle_measure_samples(const KiGame *game, const KiCpuAiClock *engine,
                                          const KiClockWork *work, KiClockCost *cost,
                                          unsigned *render, const KiCpuAiTimerWindow *timer) {
    if (!game || !engine || !engine->return_cycles || !work || !render ||
        !clock_active_pair(game) || !work->world || !work->background) {
        return false;
    }
    /* Only clock_draw appends to the arrays. Clear scalars through
     * serviced_contact, leaving unobserved offsets and damage alone. */
    memset(cost, 0, offsetof(KiClockCost, samples.offsets));
    cost->failed = false;
    cost->base = engine->return_cycles;
    cost->timer = timer;
    clock_actors(cost, work);
    if (cost->failed || cost->elapsed >= 1695456u) {
        return false;
    }
    if (!cost->work_sample.first) {
        cost->work_sample = castle_projection_sample(cost, work);
    }
    clock_contact(cost, &work->contact);
    if (cost->failed || cost->elapsed + work->background >= 1695456u) {
        return false;
    }
    if (cost->samples.serviced_contact) {
        cost->elapsed -= 291 + 11 * (timer->tick == 58);
    }
    *render = cost->elapsed + work->background;
    return true;
}

static inline bool castle_copy_samples(const KiGame *game, const KiCpuAiClock *engine,
                                       const KiClockWork *work, KiArcadeAiSamples *samples,
                                       unsigned *render, const KiCpuAiTimerWindow *timer,
                                       KiClockService *work_sample) {
    KiClockCost cost;
    if (!samples || !castle_measure_samples(game, engine, work, &cost, render, timer)) {
        return false;
    }
    if (work_sample) {
        *work_sample = cost.work_sample;
    }
    *samples = (KiArcadeAiSamples){0};
    const unsigned n = cost.samples.count;
    memcpy(samples, &cost.samples,
           offsetof(KiArcadeAiSamples, offsets) + n * sizeof samples->offsets[0]);
    memcpy(samples->damage, cost.samples.damage, n * sizeof samples->damage[0]);
    return true;
}

static inline bool ki_castle_clock_measure(const KiGame *game, const KiCpuAiClock *engine,
                                           const KiClockWork *work, KiArcadeAiSamples *samples,
                                           unsigned *render, const KiCpuAiTimerWindow *timer) {
    return castle_copy_samples(game, engine, work, samples, render, timer, NULL);
}
