/* Idle script selection and the per-fighter animation tick. */

#include "core/simulation/animation.h"

KiAnimationIdleSelection
ki_animation_idle_select_checked(unsigned player, KiCpuAiRandomChecked random, void *random_context,
                                 KiAnimationIdleRead read, void *read_context) {
    KiAnimationIdleSelection result = {.status = KI_ANIMATION_IDLE_BAD_CONTEXT};
    if (player >= 2) {
        return result;
    }
    result.source_address = 0x88006744u;
    if (!ki_cpu_ai_random_request(NULL, random, random_context, &result.random_word)) {
        result.status = KI_ANIMATION_IDLE_UNSUPPORTED_RANDOM;
        return result;
    }
    uint32_t value;
    result.status = KI_ANIMATION_IDLE_UNSUPPORTED_READ;
    result.source_address = 0x8800674cu;
    result.data_address = 0x8808bc00u + player * 0x100u;
    if (!read || !read(read_context, result.data_address, 1, &value)) {
        return result;
    }
    unsigned character = value & 255u;
    if (!character || character > 11) {
        result.status = KI_ANIMATION_IDLE_UNSUPPORTED_CHARACTER;
        return result;
    }
    result.source_address = 0x88006760u;
    result.data_address = 0x88033a5cu + character * 4u;
    if (!read(read_context, result.data_address, 4, &value)) {
        return result;
    }
    result.root = value;
    result.source_address = 0x88006764u;
    result.data_address = result.root;
    if (!read(read_context, result.data_address, 1, &value)) {
        return result;
    }
    uint32_t offset = (((value & 255u) - 1u) << 2) & result.random_word;
    result.source_address = 0x88006778u;
    result.data_address = result.root + offset + 4u;
    if (!read(read_context, result.data_address, 4, &value)) {
        return result;
    }
    result.script = value;
    result.index = offset >> 2;
    result.status = KI_ANIMATION_IDLE_SELECTED;
    result.source_address = result.data_address = 0;
    result.next_source_pc = 0x880067a8u;
    return result;
}

typedef struct {
    unsigned char frame, duration;
} IdleEntry;

typedef struct {
    const IdleEntry *entries;
    unsigned count;
} IdleScript;

#define SCRIPT(a) {a, sizeof(a) / sizeof((a)[0])}

/* Original scripts, rooted at 0x88033a5c[character]. Durations are original
 * bytes, not frame counts: each uses the fighter's +42 script rate. */
static const IdleEntry combo0[] = {{6, 3},  {7, 3},  {8, 3}, {9, 3}, {10, 3},
                                   {11, 3}, {10, 3}, {9, 3}, {8, 3}, {7, 3}};
static const IdleEntry combo1[] = {{6, 3}, {5, 3}, {4, 3}, {3, 3}, {2, 3}, {3, 3}, {4, 3}, {5, 3}};
static const IdleEntry combo2[] = {{6, 4}, {7, 4}, {8, 4}, {9, 4}, {10, 6}, {9, 5}, {8, 4}, {7, 4}};
static const IdleEntry combo3[] = {{6, 4}, {5, 4}, {4, 4}, {3, 4}, {4, 4}, {5, 4}};
static const IdleEntry fulgore0[] = {{1, 4}, {2, 4}, {3, 4}, {4, 4}, {5, 4},
                                     {6, 4}, {7, 4}, {8, 4}, {9, 4}, {10, 4}};
static const IdleEntry fulgore1[] = {{1, 4}, {2, 3}, {3, 3}, {4, 3},  {5, 3}, {6, 3},
                                     {7, 3}, {8, 3}, {9, 3}, {10, 5}, {9, 3}, {8, 3},
                                     {7, 3}, {6, 3}, {5, 3}, {4, 3},  {3, 3}, {2, 3}};
static const IdleEntry fulgore2[] = {{1, 3}, {2, 3}, {3, 2},  {4, 2}, {5, 2}, {6, 2}, {7, 2},
                                     {8, 2}, {9, 2}, {10, 2}, {1, 2}, {2, 2}, {3, 2}, {4, 2},
                                     {5, 2}, {6, 2}, {7, 2},  {8, 2}, {9, 2}, {10, 2}};
static const IdleEntry fulgore3[] = {{1, 6}, {2, 6}, {3, 5}, {4, 5}, {5, 6},
                                     {6, 6}, {7, 6}, {8, 6}, {9, 6}, {10, 6}};
static const IdleEntry sabrewulf0[] = {{1, 6}, {2, 6}, {3, 6},  {4, 6}, {5, 6}, {7, 6},
                                       {8, 6}, {9, 6}, {10, 6}, {9, 6}, {8, 6}, {7, 6},
                                       {5, 6}, {4, 6}, {3, 6},  {2, 6}};
static const IdleEntry sabrewulf1[] = {{1, 5}, {2, 5}, {3, 5},   {4, 5}, {5, 6}, {7, 7},
                                       {8, 8}, {9, 9}, {10, 12}, {9, 9}, {8, 8}, {7, 7},
                                       {5, 6}, {4, 5}, {3, 5},   {2, 5}};
static const IdleEntry jago0[] = {{1, 5}, {2, 5}, {3, 5}, {4, 5}, {5, 5},
                                  {6, 5}, {7, 5}, {8, 5}, {9, 5}, {10, 5}};
static const IdleEntry jago2[] = {{1, 3}, {2, 3}, {3, 3}, {4, 3}, {5, 3},
                                  {6, 3}, {7, 3}, {8, 3}, {9, 3}, {10, 3}};
static const IdleEntry jago3[] = {{1, 6}, {2, 7}, {3, 8}, {2, 7},  {1, 6},  {10, 6}, {9, 6},
                                  {8, 6}, {7, 6}, {6, 6}, {5, 8},  {4, 10}, {5, 8},  {6, 6},
                                  {7, 6}, {8, 6}, {9, 6}, {10, 6}, {1, 5},  {2, 5},  {3, 5},
                                  {4, 5}, {5, 5}, {6, 5}, {7, 5},  {8, 5},  {9, 5},  {10, 5}};
static const IdleEntry orchid0[] = {{1, 5}, {2, 5}, {3, 5},  {4, 5},  {5, 5},  {6, 5}, {7, 5},
                                    {8, 5}, {9, 5}, {10, 5}, {11, 5}, {12, 5}, {13, 5}};
static const IdleEntry orchid2[] = {{1, 3}, {2, 3},  {3, 3},  {4, 3},  {5, 3},  {6, 3},  {7, 3},
                                    {8, 3}, {9, 3},  {10, 3}, {11, 2}, {12, 2}, {13, 2}, {1, 3},
                                    {2, 3}, {3, 3},  {4, 3},  {5, 3},  {6, 3},  {7, 3},  {8, 3},
                                    {9, 3}, {10, 3}, {11, 2}, {12, 2}, {13, 2}};
static const IdleEntry orchid3[] = {{1, 3}, {2, 3},  {3, 3},  {4, 3},  {5, 3}, {6, 3},
                                    {7, 3}, {8, 3},  {9, 3},  {10, 3}, {9, 3}, {8, 3},
                                    {7, 3}, {6, 3},  {5, 3},  {6, 3},  {7, 3}, {8, 3},
                                    {9, 3}, {10, 3}, {11, 3}, {12, 3}, {13, 3}};
static const IdleEntry thunder0[] = {{1, 6}, {2, 6}, {3, 6}, {4, 7}, {5, 10},
                                     {6, 8}, {7, 5}, {8, 5}, {9, 5}, {10, 5}};
static const IdleEntry thunder2[] = {
    {1, 4}, {2, 4}, {3, 4}, {4, 5}, {5, 8}, {6, 6}, {7, 2}, {8, 2}, {9, 2}, {10, 2},
    {1, 3}, {2, 3}, {3, 2}, {4, 3}, {5, 5}, {6, 4}, {7, 3}, {8, 3}, {9, 4}, {10, 3},
    {1, 4}, {2, 4}, {3, 4}, {4, 5}, {5, 8}, {6, 6}, {7, 2}, {8, 2}, {9, 2}, {10, 2},
    {1, 3}, {2, 3}, {3, 2}, {4, 3}, {5, 5}, {6, 4}, {7, 3}, {8, 3}, {9, 4}, {10, 3}};
static const IdleEntry thunder3[] = {{1, 7}, {2, 8}, {3, 8}, {4, 9}, {5, 13},
                                     {6, 9}, {7, 8}, {8, 6}, {9, 5}, {10, 4}};
static const IdleEntry glacius0[] = {{1, 4}, {2, 4}, {3, 4}, {4, 4}, {5, 4},
                                     {6, 4}, {7, 4}, {8, 4}, {9, 4}, {10, 4}};
static const IdleEntry glacius2[] = {{1, 3}, {2, 3}, {3, 3}, {4, 3},  {5, 3}, {6, 3},
                                     {7, 3}, {8, 3}, {9, 3}, {10, 3}, {9, 3}, {8, 3},
                                     {7, 3}, {6, 3}, {5, 3}, {4, 3},  {3, 3}, {2, 3}};
static const IdleEntry glacius3[] = {{1, 4},  {2, 4}, {3, 5}, {4, 6}, {5, 8},
                                     {6, 11}, {7, 9}, {8, 7}, {9, 5}, {10, 4}};
static const IdleEntry cinder0[] = {{2, 3}, {3, 3}, {4, 3},  {5, 3},  {6, 3}, {7, 3},
                                    {8, 3}, {9, 3}, {10, 3}, {11, 3}, {12, 3}};
static const IdleEntry cinder1[] = {{2, 3}, {3, 3}, {4, 3}, {5, 4}, {6, 8}, {5, 4}, {4, 3}, {3, 3}};
static const IdleEntry cinder2[] = {
    {2, 2}, {3, 2}, {4, 2}, {5, 2}, {6, 2}, {7, 2}, {8, 2}, {9, 2}, {10, 2}, {11, 2}, {12, 2},
    {2, 2}, {3, 2}, {4, 2}, {5, 2}, {6, 2}, {7, 2}, {8, 2}, {9, 2}, {10, 2}, {11, 2}, {12, 2}};
static const IdleEntry riptor0[] = {
    {1, 5},  {2, 5},  {3, 5},  {4, 5}, {5, 5}, {6, 5}, {7, 5}, {8, 5}, {9, 5}, {10, 5}, {11, 5},
    {12, 5}, {11, 5}, {10, 5}, {9, 5}, {8, 5}, {7, 5}, {6, 5}, {5, 5}, {4, 5}, {3, 5},  {2, 5}};
static const IdleEntry riptor1[] = {
    {1, 5},  {2, 5},  {3, 5},  {4, 5}, {5, 5}, {6, 5}, {7, 5}, {8, 5}, {9, 5}, {10, 5}, {11, 5},
    {12, 5}, {11, 5}, {10, 5}, {9, 5}, {8, 5}, {7, 5}, {6, 5}, {5, 5}, {4, 5}, {3, 5},  {2, 5}};
static const IdleEntry riptor2[] = {
    {1, 3},  {2, 3},  {3, 3},  {4, 3}, {5, 3}, {6, 3}, {7, 3}, {8, 3}, {9, 3}, {10, 3}, {11, 3},
    {12, 3}, {11, 3}, {10, 3}, {9, 3}, {8, 3}, {7, 3}, {6, 3}, {5, 3}, {4, 3}, {3, 3},  {2, 3}};
static const IdleEntry riptor3[] = {
    {1, 3},   {2, 3},  {3, 3},  {4, 3}, {5, 3}, {6, 3}, {7, 4}, {8, 5}, {9, 6}, {10, 7}, {11, 8},
    {12, 10}, {11, 9}, {10, 8}, {9, 7}, {8, 6}, {7, 5}, {6, 4}, {5, 3}, {4, 3}, {3, 3},  {2, 3}};
static const IdleEntry spinal0[] = {{1, 8}, {2, 7}, {3, 7}, {4, 7}, {5, 7},
                                    {6, 7}, {7, 7}, {8, 7}, {9, 7}, {10, 7}};
static const IdleEntry spinal1[] = {
    {1, 7}, {2, 6}, {3, 5}, {4, 4}, {5, 3}, {6, 3}, {7, 3}, {8, 3}, {9, 3}, {10, 3},
    {1, 3}, {2, 3}, {3, 3}, {4, 3}, {5, 3}, {6, 3}, {7, 3}, {8, 3}, {9, 3}, {10, 3},
    {1, 3}, {2, 3}, {3, 3}, {4, 3}, {5, 3}, {6, 3}, {7, 3}, {8, 3}, {9, 3}, {10, 5}};
static const IdleEntry spinal2[] = {{1, 8}, {2, 7}, {3, 7},  {4, 7}, {5, 7}, {6, 7},  {7, 7},
                                    {8, 7}, {9, 7}, {10, 7}, {9, 6}, {8, 7}, {7, 7},  {6, 7},
                                    {5, 7}, {6, 7}, {7, 7},  {8, 7}, {9, 7}, {10, 7}, {9, 6},
                                    {8, 6}, {7, 6}, {6, 6},  {5, 6}, {4, 6}, {3, 6},  {2, 6}};
static const IdleEntry spinal3[] = {{1, 8},  {2, 7}, {3, 7}, {4, 7}, {5, 7}, {6, 8}, {7, 9},
                                    {8, 12}, {7, 8}, {6, 7}, {5, 7}, {4, 6}, {3, 6}, {2, 5}};
static const IdleEntry eyedol0[] = {{1, 5}, {2, 4}, {3, 4},  {4, 3},  {5, 4},  {6, 3}, {7, 2},
                                    {8, 4}, {9, 3}, {10, 2}, {11, 3}, {12, 4}, {13, 6}};
static const IdleEntry eyedol2[] = {{1, 8}, {2, 6}, {3, 6},  {4, 5},  {5, 6},  {6, 5}, {7, 4},
                                    {8, 6}, {9, 5}, {10, 4}, {11, 5}, {12, 6}, {13, 7}};
static const IdleEntry eyedol3[] = {{1, 3}, {2, 2}, {3, 2},  {4, 3},  {5, 2},  {6, 3}, {7, 2},
                                    {8, 2}, {9, 3}, {10, 2}, {11, 3}, {12, 3}, {13, 4}};
static const IdleScript scripts[KI_CHARACTER_COUNT][4] = {
    {SCRIPT(combo0), SCRIPT(combo1), SCRIPT(combo2), SCRIPT(combo3)},
    {SCRIPT(fulgore0), SCRIPT(fulgore1), SCRIPT(fulgore2), SCRIPT(fulgore3)},
    {SCRIPT(sabrewulf0), SCRIPT(sabrewulf1)},
    {SCRIPT(jago0), SCRIPT(jago0), SCRIPT(jago2), SCRIPT(jago3)},
    {SCRIPT(orchid0), SCRIPT(orchid0), SCRIPT(orchid2), SCRIPT(orchid3)},
    {SCRIPT(thunder0), SCRIPT(thunder0), SCRIPT(thunder2), SCRIPT(thunder3)},
    {SCRIPT(glacius0), SCRIPT(glacius0), SCRIPT(glacius2), SCRIPT(glacius3)},
    {SCRIPT(cinder0), SCRIPT(cinder1), SCRIPT(cinder2)},
    {SCRIPT(riptor0), SCRIPT(riptor1), SCRIPT(riptor2), SCRIPT(riptor3)},
    {SCRIPT(spinal0), SCRIPT(spinal1), SCRIPT(spinal2), SCRIPT(spinal3)},
    {SCRIPT(eyedol0), SCRIPT(eyedol0), SCRIPT(eyedol2), SCRIPT(eyedol3)}};

static unsigned choose_variant(KiAnimationState *s) {
    /* Deliberate reproducibility approximation: original 0x88005bdc XORs
     * MIPS CP0 Count into a shared RNG. Native CPU timing cannot reproduce
     * that exact random stream. Preserve all four choices and their timing. */
    uint32_t x = s->rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng_state = x;
    return (x >> 2) & 3;
}

void ki_animation_reset(KiAnimationState *s, unsigned player) {
    /* Initial phase from restored state's three-frame warmup measurement.
     * The camera and positions equal the untouched state's initial values. */
    *s = (KiAnimationState){.group = 0,
                            .frame = player ? 3 : 6,
                            .timer_q8 = player ? 498 : 183,
                            .rng_state = player ? 0x46554c47 : 0x434f4d42,
                            .idle_variant = 1,
                            .idle_next = player ? 3 : 1,
                            .script_active = 1};
}

unsigned ki_animation_idle_entry(const KiAnimationState *s, unsigned player, const KiFighter *f) {
    (void)player;
    if (f->frozen || f->action_visual || f->animation >= KI_ANIM_CROUCH) {
        return 0;
    }
    /* 06678 PC0 enters066f8 directly; a completed script also executes066f4. */
    if (!s->script_active) {
        return 1;
    }
    return s->timer_q8 < 256 && s->idle_next >= scripts[f->character][s->idle_variant].count ? 3
                                                                                             : 0;
}

void ki_animation_tick_choice(KiAnimationState *s, unsigned player, const KiFighter *fighter,
                              int choice) {
    player = fighter->character;
    if (fighter->frozen) {
        return;
    }
    if (fighter->action_visual) {
        s->group = fighter->action_group;
        s->frame = fighter->action_frame;
        s->timer_q8 = fighter->action_timer_q8;
        s->script_active = 0;
        return;
    }
    if (fighter->animation >= KI_ANIM_CROUCH) {
        s->group = fighter->motion_group;
        s->frame = fighter->motion_frame;
        s->timer_q8 = fighter->motion_timer_q8;
        s->script_active = 0;
        return;
    }
    int read_frame = !s->script_active || s->timer_q8 < 256;
    if (read_frame) {
        const IdleScript *script = &scripts[player][s->idle_variant];
        if (!s->script_active || s->idle_next >= script->count) {
            s->idle_variant = choose_variant(s) & (player == 7 ? 2 : player == 2 ? 1 : 3);
            if (choice >= 0 && choice < (player == 7 ? 3 : player == 2 ? 2 : 4)) {
                s->idle_variant = (unsigned)choice;
            }
            s->idle_next = 0;
            s->script_active = 1;
            script = &scripts[player][s->idle_variant];
        }
        IdleEntry entry = script->entries[s->idle_next++];
        s->frame = entry.frame;
        int rate = fighter->script_rate ? fighter->script_rate : 208;
        s->timer_q8 = (s->timer_q8 & 255) + ((int)entry.duration << 16) / rate;
        s->group = 0;
    }
    s->timer_q8 -= 256;
    /* The arcade runs its script update before walking overrides the frame.
     * Keeping this order matters for residual timer on release to idle. */
    if (fighter->animation != KI_ANIM_IDLE) {
        s->group = 1;
        s->frame = fighter->walk_frame;
        s->script_active = 0;
    }
}

void ki_animation_tick(KiAnimationState *s, unsigned p, const KiFighter *f) {
    ki_animation_tick_choice(s, p, f, -1);
}
