/* Reached original Sabre jump/walk source boundaries in actual KiGame owners.
 * Inputs/owners are conditioned; no new natural raw-motion or whole-tick claim. */
#include "core/game/game.h"
#include "core/stages.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static void initialize(KiGame *g, unsigned p) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, 0));
    g->simulation.stage = 0; /* Explicit admitted stored-stage boundary. */
    g->combat.input.cursor = 57;
    g->combat.input.count = 256;
    g->combat.input.held[p] = 0;
    g->combat.input.pressed[p] = 0xa55a;
    g->combat.input.released[p] = 0x5aa5;
    for (unsigned i = 0; i < 256; ++i) {
        g->combat.input.samples[p][i] = 0xffff0000u | i;
        g->combat.input.samples[1 - p][i] = 0x80000000u | i;
    }
    g->simulation.axis_x = 256;
    g->simulation.axis_z = 0;
    g->simulation.fighters[p].motion_axis_x = 256;
    g->simulation.fighters[p].motion_axis_z = 0;
    g->simulation.fighters[p].motion_rate = 208;
    g->simulation.fighters[p].walk_phase_q8 = 512;
    g->simulation.fighters[p].push_notice = 0xa1b2c309;
    g->simulation.fighters[p].action_mask = 0xffff;
    g->simulation.fighters[p].command_mask = 0xa55a;
    g->simulation.fighters[p].screen_x_q16 = 100;
    g->simulation.fighters[1 - p].screen_x_q16 = 200;
    g->combat.commands[p].action_tick = 0x1234;
    g->combat.ai_actors[p].hint.category = 13;
    g->cpu_ai_state.reserved[8] = 197;
    g->cpu_ai_output[13] = 253;
}

static void unchanged_inputs(const KiGame *a, const KiGame *b, unsigned p) {
    assert(!memcmp(&a->combat.input, &b->combat.input, sizeof a->combat.input));
    assert(!memcmp(&a->cpu_ai_state, &b->cpu_ai_state, sizeof a->cpu_ai_state));
    assert(!memcmp(a->cpu_ai_output, b->cpu_ai_output, sizeof a->cpu_ai_output));
    assert(!memcmp(&a->cpu_ai_globals, &b->cpu_ai_globals, sizeof a->cpu_ai_globals));
    assert(!memcmp(&a->effects, &b->effects, sizeof a->effects));
    assert(!memcmp(&a->combat.ai_actors, &b->combat.ai_actors, sizeof a->combat.ai_actors));
    assert(!memcmp(&a->simulation.fighters[1 - p], &b->simulation.fighters[1 - p],
                   sizeof a->simulation.fighters[1 - p]));
    assert(a->simulation.tick == b->simulation.tick);
    assert(a->match_clock == b->match_clock);
    KiGame allowed;
    memcpy(&allowed, a, sizeof allowed);
    /* Direct action setup owns these selected actor projections only. */
    memcpy(&allowed.simulation.fighters[p], &b->simulation.fighters[p],
           sizeof b->simulation.fighters[p]);
    memcpy(&allowed.combat.players[p], &b->combat.players[p], sizeof b->combat.players[p]);
    memcpy(&allowed.combat.commands[p], &b->combat.commands[p], sizeof b->combat.commands[p]);
    memcpy(&allowed.combat.guards[p], &b->combat.guards[p], sizeof b->combat.guards[p]);
    memcpy(&allowed.combat.cancels[p], &b->combat.cancels[p], sizeof b->combat.cancels[p]);
    allowed.combat.base_group[p] = 28; /* Original action 12 descriptor group. */
    assert(!memcmp(&allowed, b, sizeof allowed));
}

static void same_wire(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912 && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void no_jump(unsigned p, unsigned reason) {
    KiGame g, before;
    initialize(&g, p);
    g.combat.input.held[p] = 0x40;
    uint8_t round = 32, actor46 = 0;
    switch (reason) {
    case 0:
        g.combat.input.held[p] = 0;
        g.combat.input.pressed[p] = 0x40;
        break;
    case 1:
        g.simulation.fighters[p].action_mask &= (uint16_t)~0x40u;
        break;
    case 2:
        round = 33;
        break;
    case 3:
        actor46 = 1;
        break;
    case 4:
        g.combat.vitals[p].life_q8 = 0x10000;
        break;
    default:
        assert(0 && "unknown no-jump fixture");
    }
    memcpy(&before, &g, sizeof g);
    KiRawMotionResult r = ki_combat_jump_raw_state(&g.combat, &g.simulation, p, round, actor46);
    if (r.status != KI_RAW_MOTION_NO_JUMP) {
        fprintf(stderr, "no-jump slot%u reason%u status%d stage%u facing%d\n", p, reason,
                (int)r.status, g.simulation.stage, g.simulation.fighters[p].facing);
    }
    assert(r.status == KI_RAW_MOTION_NO_JUMP && r.missing_frame == 0);
    assert(!memcmp(&g, &before, sizeof g));
}

static void jumps(unsigned p) {
    /* Sabre original movement6F11C +08/+10/+18 all dispatch action12.
     * Source descriptor6ECC4 is script6BE30/group28/flags2/class0. */
    for (unsigned variant = 0; variant < 5; ++variant) {
        KiGame g, before;
        initialize(&g, p);
        KiFighter *f = &g.simulation.fighters[p];
        f->facing = -1; /* Deliberately disagrees with toward-right screen68. */
        g.combat.input.held[p] = (uint16_t)(variant == 0 ? 0xc0 : variant == 2 ? 0x140 : 0x3c0);
        if (variant == 4) {
            f->facing = 1;
            f->screen_x_q16 = 300;
        }
        if (variant == 3) {
            f->animation = KI_ANIM_LANDING;
            f->motion_controls = true;
            f->screen_x_q16 = INT32_MAX;
            g.simulation.fighters[1 - p].screen_x_q16 = INT32_MIN;
        }
        f->velocity_x_q8 = 77;
        memcpy(&before, &g, sizeof g);
        KiRawMotionResult r = ki_combat_jump_raw_state(&g.combat, &g.simulation, p, 32, 0);
        assert(r.status == KI_RAW_MOTION_JUMP_STARTED && !r.missing_frame);
        assert(f->velocity_x_q8 == (variant == 0 ? 0 : variant == 2 ? -960 : 1024));
        assert(f->velocity_y_q8 == (variant == 0 ? 2816 : 2688));
        assert(f->gravity == (variant == 2 ? 168 : 152));
        assert(g.combat.players[p].script == 0x8806be30u && g.combat.players[p].action == 12);
        assert(g.combat.players[p].group == 28 && g.combat.players[p].flags == 2);
        assert(g.combat.players[p].active && !g.combat.players[p].error);
        assert(g.combat.commands[p].action == 12 && !g.combat.commands[p].combo);
        assert(f->action_mask == 0x3f && f->command_mask == 0x3f);
        assert(f->motion_axis_x == 256 && f->motion_axis_z == 0);
        assert(g.combat.commands[p].action_tick == 0x1234);              /* No03840/F6. */
        assert(f->animation == before.simulation.fighters[p].animation); /* No eager VM. */
        assert(f->motion_controls == before.simulation.fighters[p].motion_controls);
        assert(f->push_notice == 0xa1b2c300 && f->walk_phase_q8 == 0);
        assert(f->x_q8 == before.simulation.fighters[p].x_q8);
        unchanged_inputs(&before, &g, p);
    }
}

typedef struct {
    uint16_t held, rate, phase, expected_phase;
    int facing, dx, dz;
    unsigned frame;
} WalkCase;

static void walks(unsigned p) {
    /* Fixed original source arithmetic, not a reimplementation oracle.
     * Interior512, rate208: step260; Sabre forward576/back384. */
    static const WalkCase cases[] = {
        {0x300, 208, 512, 512, 1, -312, -156, 1},  {0x300, 208, 512, 512, -1, 468, 234, 1},
        {0x200, 208, 512, 772, 1, 468, 234, 2},    {0x100, 208, 512, 252, 1, -312, -156, 1},
        {0x200, 208, 512, 252, -1, -312, -156, 1}, {0x100, 208, 512, 772, -1, 468, 234, 2},
        {0x300, 0, 512, 512, 1, 0, 0, 1},          {0x200, 0, 0xffff, 11519, 1, 0, 0, 15},
        {0x200, 256, 512, 832, 1, 576, 288, 2},    {0x200, 0xffff, 512, 510, 1, -3, -2, 1},
        {0x300, 208, 0, 0, 1, -312, -156, 1}};
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        const WalkCase *c = &cases[i];
        KiGame g, expected;
        initialize(&g, p);
        KiFighter *f = &g.simulation.fighters[p];
        f->facing = c->facing;
        f->walk_phase_q8 = c->phase;
        f->motion_rate = c->rate;
        f->velocity_x_q8 = 123; /* Walking localS6 is not actor28. */
        g.combat.input.held[p] = c->held;
        g.combat.players[p].frame = 13;
        g.combat.base_group[p] = 0xa5;
        g.combat.players[p].group = 77;
        g.combat.players[p].script = 0x8806b2f8;
        g.combat.players[p].timer_q8 = 12345;
        g.simulation.axis_z = 128;
        memcpy(&expected, &g, sizeof g);
        KiFighter *e = &expected.simulation.fighters[p];
        e->motion_axis_x = 256;
        e->motion_axis_z = 128;
        e->push_notice = 0xa1b2c300;
        e->walk_phase_q8 = c->expected_phase;
        /* Slot1 negates source axes before products. These ordinary table
         * products are exact multiples, except negative-rate case floors. */
        if (p && c->rate == 0xffff) {
            e->x_q8 += 2;
            e->depth_q8 += 1;
        } else {
            e->x_q8 += p ? -c->dx : c->dx;
            e->depth_q8 += p ? -c->dz : c->dz;
        }
        e->walk_frame = (uint16_t)c->frame;
        expected.combat.players[p].frame = c->frame;
        expected.combat.base_group[p] = 1;
        expected.combat.players[p].group = 1;
        expected.combat.players[p].script = 0;
        KiRawMotionResult r = ki_combat_walk_raw_state(&g.combat, &g.simulation, p);
        assert(r.status == KI_RAW_MOTION_WALK_DONE && !r.missing_frame);
        assert(!memcmp(&g, &expected, sizeof g));
    }
}

static void passive(unsigned p) {
    static const unsigned notices[] = {0, 5, 6, 6};
    for (unsigned i = 0; i < 4; ++i) {
        KiGame g, expected;
        initialize(&g, p);
        g.combat.input.held[p] = 0;
        g.combat.input.pressed[p] = 0x300; /* High directions cannot move. */
        g.combat.players[p].flags = i == 3 ? 1 : 0;
        g.combat.players[p].frame = 13;
        g.combat.base_group[p] = 0xa5;
        g.combat.players[p].group = 77;
        g.combat.players[p].script = 0x8806b2f8;
        g.combat.players[p].timer_q8 = 12345;
        g.simulation.fighters[p].push_notice = 0xa1b2c300u | notices[i];
        memcpy(&expected, &g, sizeof g);
        KiFighter *e = &expected.simulation.fighters[p];
        e->walk_phase_q8 = 0;
        e->push_notice = 0xa1b2c300u | (notices[i] ? notices[i] - 1 : 0);
        if (i == 2) {
            e->walk_phase_q8 = 320;
            e->walk_frame = 1;
            expected.combat.players[p].frame = 1;
            expected.combat.base_group[p] = 1;
            expected.combat.players[p].group = 1;
            expected.combat.players[p].script = 0;
        }
        KiRawMotionResult r = ki_combat_walk_raw_state(&g.combat, &g.simulation, p);
        assert(r.status == KI_RAW_MOTION_WALK_DONE && !r.missing_frame);
        assert(!memcmp(&g, &expected, sizeof g));
    }
}

static void special_walks(unsigned p) {
    KiGame g, expected;
    initialize(&g, p);
    g.combat.input.held[p] = 0x200;
    g.simulation.fighters[p].facing = 1;
    g.simulation.fighters[p].motion_rate = 1;
    g.simulation.axis_x = 257;
    memcpy(&expected, &g, sizeof g);
    KiFighter *e = &expected.simulation.fighters[p];
    e->motion_axis_x = 257;
    e->push_notice = 0xa1b2c300;
    e->walk_phase_q8 = 513;
    e->walk_frame = 1;
    e->x_q8 += p ? -3 : 2; /* 1*576*257>>16:2; negative:-3. */
    expected.combat.players[p].frame = 1;
    expected.combat.base_group[p] = 1;
    expected.combat.players[p].group = 1;
    expected.combat.players[p].script = 0;
    KiRawMotionResult r = ki_combat_walk_raw_state(&g.combat, &g.simulation, p);
    assert(r.status == KI_RAW_MOTION_WALK_DONE && !memcmp(&g, &expected, sizeof g));
    initialize(&g, p);
    g.combat.input.held[p] = 0x200;
    g.combat.players[p].flags = 1;
    memcpy(&expected, &g, sizeof g);
    e = &expected.simulation.fighters[p];
    e->walk_phase_q8 = p ? 252 : 772;
    e->push_notice = 0xa1b2c300;
    r = ki_combat_walk_raw_state(&g.combat, &g.simulation, p);
    assert(r.status == KI_RAW_MOTION_CROUCH_CONTINUE && !r.missing_frame);
    assert(!memcmp(&g, &expected, sizeof g));
}

static void width_and_wrap(void) {
    KiGame g, expected;
    initialize(&g, 0);
    g.combat.input.held[0] = 0x300;
    g.combat.players[0].frame = 0x1234ab07u;
    g.simulation.fighters[0].walk_frame = 0xab07;
    g.simulation.fighters[0].x_q8 = INT32_MIN + 100;
    g.simulation.fighters[0].depth_q8 = INT32_MIN + 100;
    g.simulation.axis_z = 128;
    memcpy(&expected, &g, sizeof g);
    KiFighter *e = &expected.simulation.fighters[0];
    e->motion_axis_z = 128;
    e->push_notice = 0xa1b2c300;
    e->x_q8 = INT32_MAX - 211;
    e->depth_q8 = INT32_MAX - 55;
    e->walk_frame = 0xab01;
    expected.combat.players[0].frame = 0x1234ab01u;
    expected.combat.base_group[0] = 1;
    expected.combat.players[0].group = 1;
    expected.combat.players[0].script = 0;
    KiRawMotionResult r = ki_combat_walk_raw_state(&g.combat, &g.simulation, 0);
    assert(r.status == KI_RAW_MOTION_WALK_DONE && !memcmp(&g, &expected, sizeof g));
    /* Native upper-frame canaries are not claims about unowned source15;
     * this isolated source-width fixture deliberately does not serialize. */
}

static void missing_frame(void) {
    KiGame g, expected;
    initialize(&g, 0);
    g.combat.input.held[0] = 0x200;
    g.simulation.fighters[0].facing = 1;
    g.simulation.fighters[0].motion_rate = 32767;
    g.simulation.fighters[0].walk_phase_q8 = 32767;
    g.simulation.axis_z = 128;
    g.combat.players[0].script = 0x8806b2f8;
    memcpy(&expected, &g, sizeof g);
    KiFighter *e = &expected.simulation.fighters[0];
    e->motion_axis_z = 128;
    e->push_notice = 0xa1b2c300;
    e->walk_phase_q8 = 0xf2fd;
    e->x_q8 += 8189;
    e->depth_q8 -= 28674; /* Wrapped LO products. */
    KiRawMotionResult r = ki_combat_walk_raw_state(&g.combat, &g.simulation, 0);
    assert(r.status == KI_RAW_MOTION_MISSING_FRAME && r.missing_frame == 0x8806b324u);
    assert(!memcmp(&g, &expected, sizeof g)); /* World precedes missing frame. */
    initialize(&g, 0);
    g.combat.input.held[0] = 0x200;
    g.simulation.fighters[0].facing = 1;
    g.simulation.fighters[0].motion_rate = 0;
    g.simulation.fighters[0].walk_phase_q8 = 0x8000;
    g.simulation.axis_x = 257;
    g.simulation.axis_z = 128;
    memcpy(&expected, &g, sizeof g);
    e = &expected.simulation.fighters[0];
    e->motion_axis_x = 257;
    e->motion_axis_z = 128;
    e->push_notice = 0xa1b2c300;
    e->walk_phase_q8 = 0xad00;
    r = ki_combat_walk_raw_state(&g.combat, &g.simulation, 0);
    /* Full registerFFFFAD00>>8 = 00FFFFAD; the preceding SH storesAD00.
     * A truncated phase indexAD would incorrectly report8806B2DF. */
    assert(r.status == KI_RAW_MOTION_MISSING_FRAME && r.missing_frame == 0x8906b1dfu);
    assert(!memcmp(&g, &expected, sizeof g));
}

static void invalid(void) {
    KiGame g, before;
    initialize(&g, 0);
#define BAD(R, S, P)                                                                               \
    do {                                                                                           \
        KiRawMotionResult r = ki_combat_walk_raw_state(R, S, P);                                   \
        assert(r.status == KI_RAW_MOTION_BAD_CONTEXT && !r.missing_frame);                         \
        r = ki_combat_jump_raw_state(R, S, P, 0, 0);                                               \
        assert(r.status == KI_RAW_MOTION_BAD_CONTEXT && !r.missing_frame);                         \
        assert(!memcmp(&g, &before, sizeof g));                                                    \
    } while (0)
    memcpy(&before, &g, sizeof g);
    BAD(NULL, &g.simulation, 0);
    BAD(&g.combat, NULL, 0);
    BAD(&g.combat, &g.simulation, 2);
    g.simulation.stage = 1;
    memcpy(&before, &g, sizeof g);
    BAD(&g.combat, &g.simulation, 0);
    g.simulation.stage = 0;
    g.simulation.fighters[0].character = KI_CHARACTER_COMBO;
    memcpy(&before, &g, sizeof g);
    BAD(&g.combat, &g.simulation, 0);
    g.simulation.fighters[0].character = KI_CHARACTER_SABREWULF;
    g.simulation.fighters[0].facing = 0;
    memcpy(&before, &g, sizeof g);
    BAD(&g.combat, &g.simulation, 0);
#undef BAD
    initialize(&g, 0);
    for (unsigned flag = 2; flag <= 4; flag += 2) {
        g.combat.players[0].flags = flag;
        memcpy(&before, &g, sizeof g);
        KiRawMotionResult r = ki_combat_walk_raw_state(&g.combat, &g.simulation, 0);
        assert(r.status == KI_RAW_MOTION_BAD_CONTEXT && !memcmp(&g, &before, sizeof g));
    }
}

static void actual_stage3(unsigned p) {
    KiGame g, before, expected, restored;
    assert(ki_game_reset_players(&g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, 0));
    assert(g.simulation.stage ==
           KI1_STAGE_MOUNTAIN_TEMPLE); /* Actual owner; no stage assignment. */
    KiFighter *f = &g.simulation.fighters[p];
    f->facing = 1;
    f->motion_rate = 208;
    f->walk_phase_q8 = 512;
    f->push_notice = 0xa1b2c309;
    g.simulation.axis_x = 256;
    g.simulation.axis_z = 0;
    g.combat.input.held[p] = 0x300;
    memcpy(&before, &g, sizeof g);
    KiRawMotionResult r = ki_combat_jump_raw_state(&g.combat, &g.simulation, p, 0, 0);
    assert(r.status == KI_RAW_MOTION_BAD_CONTEXT && !r.missing_frame);
    assert(!memcmp(&g, &before, sizeof g)); /* Stage3 walk admission does not admit jump. */
    memcpy(&expected, &g, sizeof g);
    KiFighter *e = &expected.simulation.fighters[p];
    e->motion_axis_x = 256;
    e->motion_axis_z = 0;
    e->push_notice = 0xa1b2c300;
    e->walk_frame = 1;
    e->x_q8 += p ? 312 : -312;
    expected.combat.players[p].frame = 1;
    expected.combat.base_group[p] = 1;
    expected.combat.players[p].group = 1;
    expected.combat.players[p].script = 0;
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&g, wire, sizeof wire);
    assert(n == 94912 && ki_game_load(&restored, wire, n));
    r = ki_combat_walk_raw_state(&g.combat, &g.simulation, p);
    assert(r.status == KI_RAW_MOTION_WALK_DONE && !r.missing_frame);
    assert(!memcmp(&g, &expected, sizeof g));
    r = ki_combat_walk_raw_state(&restored.combat, &restored.simulation, p);
    assert(r.status == KI_RAW_MOTION_WALK_DONE && !r.missing_frame);
    same_wire(&g, &restored);
    assert(g.simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE &&
           restored.simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE);
    assert(ki_game_save(&g, wire, sizeof wire) == n && ki_game_load(&restored, wire, n));
    same_wire(&g, &restored);
}

static void retained(unsigned p) {
    KiGame a, b, other;
    initialize(&a, p);
    initialize(&other, 1 - p);
    a.combat.input.held[p] = 0x300;
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&a, wire, sizeof wire);
    assert(n == 94912 && ki_game_load(&b, wire, n));
    assert(ki_combat_walk_raw_state(&a.combat, &a.simulation, p).status == KI_RAW_MOTION_WALK_DONE);
    (void)ki_combat_walk_raw_state(&other.combat, &other.simulation, 1 - p);
    assert(ki_combat_walk_raw_state(&b.combat, &b.simulation, p).status == KI_RAW_MOTION_WALK_DONE);
    same_wire(&a, &b);
    assert(ki_game_save(&a, wire, sizeof wire) == n && ki_game_load(&b, wire, n));
    /* No phase reseeding: repeated opposing directions retain512 again. */
    assert(ki_combat_walk_raw_state(&a.combat, &a.simulation, p).status == KI_RAW_MOTION_WALK_DONE);
    assert(ki_combat_walk_raw_state(&b.combat, &b.simulation, p).status == KI_RAW_MOTION_WALK_DONE);
    same_wire(&a, &b);
    a.combat.input.held[p] = b.combat.input.held[p] = 0x40;
    assert(ki_combat_jump_raw_state(&a.combat, &a.simulation, p, 32, 0).status ==
           KI_RAW_MOTION_JUMP_STARTED);
    assert(ki_combat_jump_raw_state(&b.combat, &b.simulation, p, 32, 0).status ==
           KI_RAW_MOTION_JUMP_STARTED);
    same_wire(&a, &b);
    assert(ki_game_save(&a, wire, sizeof wire) == n && ki_game_load(&b, wire, n));
    same_wire(&a, &b);
    KiGame before;
    memcpy(&before, &b, sizeof b);
    /* Jump masks3F exclude another heldUp; continue from actual postjump
     * checkpoint without repairing/reseeding any actor owner. */
    (void)ki_combat_walk_raw_state(&other.combat, &other.simulation, 1 - p);
    assert(ki_combat_jump_raw_state(&b.combat, &b.simulation, p, 32, 0).status ==
           KI_RAW_MOTION_NO_JUMP);
    assert(!memcmp(&b, &before, sizeof b));
}

/* Exercise the ordinary animation and walk paths separately from the
 * checked raw helper. A zero rate preserves legacy checkpoint timing. */
static void cabinet_rates(unsigned p) {
    static const int rates[] = {0, 208, 320};
    for (unsigned i = 0; i < 3; ++i) {
        KiGame g;
        initialize(&g, p);
        KiFighter *f = &g.simulation.fighters[p];
        f->script_rate = rates[i];
        f->motion_rate = 208;
        KiAnimationState idle = {0};
        ki_animation_tick_choice(&idle, p, f, 0);
        assert(idle.frame == 1 && idle.timer_q8 == (i == 2 ? 0x3cc : 1634));
        f->motion_rate = rates[i];
        f->script_rate = 208;
        f->walk_phase_q8 = 0;
        int x = f->x_q8;
        int sign = p ? -1 : 1;
        ki_simulation_resume_walk(&g.simulation, p, sign, f->character);
        assert(f->walk_phase_q8 == (i == 2 ? 400 : 260));
        assert(f->x_q8 == x + sign * (i == 2 ? 720 : 468));
        ki_simulation_resume_walk(&g.simulation, p, -sign, f->character);
        assert(!f->walk_phase_q8 && f->x_q8 == x + sign * (i == 2 ? 240 : 156));
        ki_simulation_crouch_input(f, -sign);
        assert(f->walk_phase_q8 == 45 * 256 - (i == 2 ? 400 : 260));
        /* 354C and 384C each call the VM on touchdown. At 320 the
         * first call consumes two poses, leaving 0x165 before 384C. */
        f->script_rate = rates[i];
        f->animation = KI_ANIM_JUMP;
        f->reaction_landing = true;
        f->velocity_y_q8 = -256;
        f->elevation_q8 = ki_simulation_ground(&g.simulation, p);
        const KiInput neutral[2] = {0};
        ki_simulation_tick_inputs(&g.simulation, neutral);
        assert(f->animation == KI_ANIM_LANDING && f->motion_frame == 19 && f->motion_index == 2);
        assert(f->motion_timer_q8 == (i == 2 ? 0x65 : 433));
        ki_simulation_tick_inputs(&g.simulation, neutral);
        assert(f->motion_timer_q8 == (i == 2 ? 0x31 : 177));
    }
}

int main(void) {
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned reason = 0; reason < 5; ++reason) {
            no_jump(p, reason);
        }
        jumps(p);
        cabinet_rates(p);
        walks(p);
        passive(p);
        special_walks(p);
        retained(p);
        actual_stage3(p);
    }
    invalid();
    missing_frame();
    width_and_wrap();
    puts("raw Sabre motion contexts passed");
    return 0;
}
