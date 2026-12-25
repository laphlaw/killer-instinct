/* Inactive02880 gate binding to actual KiGame owners (AI-07.33..36).
 * argv[1] is `tools/verify/working_input_oracle.py --domain native` output: decisions
 * and read order executed from the retained original image's instruction words.
 * Each context is written into the bound native owners; the binder/selector must
 * match the original decision, or stop as MISSING at the first reached unbound
 * field. All twelve are bound on flat equal-depth stages (AI-07.36). */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include "core/stages.h"
#include <assert.h>
#include <fenv.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BIT(field) (1u << KI_WORKING_GATE_##field)
static const uint32_t bound = BIT(FINISHING_TYPE) | BIT(MATCH_CLOCK) | BIT(LIFE) | BIT(DANGER) |
                              BIT(BOSS_DEATH_TICKS) | BIT(FINISH_COMMITTED) | BIT(RESULT_TICKS) |
                              BIT(ROUND_TICKS) | BIT(COUNTER_6229) | BIT(ROUND_LOSER) |
                              BIT(FACING) | BIT(DISTANCE);
static KiGame game;

static void initialize(void) {
    assert(ki_game_reset_players(&game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
}

static void expect_same_gates(const KiWorkingInputGates *a, const KiWorkingInputGates *b) {
    assert(a->present == b->present && a->finishing_type == b->finishing_type &&
           a->match_clock == b->match_clock && a->life == b->life &&
           a->boss_death_ticks == b->boss_death_ticks &&
           a->finish_committed == b->finish_committed && a->result_ticks == b->result_ticks &&
           a->round_ticks == b->round_ticks && a->round_loser == b->round_loser &&
           a->facing == b->facing);
}

/* Distinctive owner values, raw widths and per-slot owners. */
static void owners(void) {
    initialize();
    game.cpu_ai_state.reserved[8] = 0x5a;
    game.cpu_ai_state.reserved[9] = 0xa7; /* 9f11 is not the gate byte. */
    game.match_clock = 0x80090531u;
    game.combat.vitals[0].life_q8 = 0x1234;
    game.combat.vitals[1].life_q8 = 0;
    game.combat.vitals[0].danger = 0x2b;
    game.combat.vitals[1].danger = 0;
    game.combat.boss_death_ticks = 0x0102;
    game.combat.finish_committed = 0x12b; /* Raw U wire keeps one byte. */
    game.combat.finishing.result_ticks = 0xc3;
    game.combat.round_ticks = 0x120;
    game.combat.round_loser = 1;
    game.combat.round_6229 = 0x6f;
    game.simulation.fighters[0].facing = 1;
    game.simulation.fighters[1].facing = -1;
    for (unsigned p = 0; p < 2; ++p) {
        KiGame copy = game;
        KiWorkingInputGates g = ki_game_working_input_gates(&game, p);
        assert(!memcmp(&copy, &game, sizeof game)); /* Read only. */
        assert(g.present == bound);
        assert(g.finishing_type == 0x5a && g.match_clock == 0x80090531u);
        assert(g.life == (p ? 0 : 0x1234) && g.boss_death_ticks == 0x0102);
        assert(g.finish_committed == 0x2b && g.result_ticks == 0xc3 && g.round_ticks == 0x20);
        assert(g.round_loser == 1 && g.facing == (p ? -2 : 2));
        assert(g.counter_6229 == 0x6f && g.danger == (p ? 0 : 0x2b));
        assert(g.distance == game.simulation.separation_distance_q8);
    }
    /* Unrepresentable native values stay absent rather than truncate. */
    game.combat.vitals[0].life_q8 = 0x10000;
    game.combat.vitals[0].danger = 0x100;
    game.combat.boss_death_ticks = 0xffff; /* Native saturation; original SH wraps. */
    game.combat.round_loser = 2;
    game.simulation.fighters[0].facing = 0;
    KiWorkingInputGates g = ki_game_working_input_gates(&game, 0);
    assert(g.present == (bound & ~(BIT(LIFE) | BIT(DANGER) | BIT(BOSS_DEATH_TICKS) |
                                   BIT(ROUND_LOSER) | BIT(FACING))));
    game.combat.boss_death_ticks = 0xfffe;
    assert(ki_game_working_input_gates(&game, 0).present & BIT(BOSS_DEATH_TICKS));
}

/* Unbound native fields never enter the gate view. */
static void isolation(void) {
    initialize();
    KiWorkingInputGates base0 = ki_game_working_input_gates(&game, 0);
    KiWorkingInputGates base1 = ki_game_working_input_gates(&game, 1);
    game.simulation.axis_x = 77;
    game.simulation.axis_z = -5;
    game.combat.freeze_ticks = 9;
    game.combat.pending_freeze = 3;
    game.combat.danger_lock = 43;
    game.combat.finishing.result_owner = 9;
    game.combat.boss_death_player = 1;
    game.combat.boss_death_kind = 1;
    game.combat.vitals[1].second_bar = 1;
    for (unsigned i = 0; i < sizeof game.cpu_ai_state.reserved; ++i) {
        if (i != 8) {
            game.cpu_ai_state.reserved[i] ^= 0xff;
        }
    }
    memset(game.cpu_ai_output, 0xee, sizeof game.cpu_ai_output);
    game.clock_counter = 0x1234;
    game.clock_half = 0x2200;
    game.combat.vitals[0].second_bar = 1;
    game.combat.vitals[0].received_hits = 7;
    KiWorkingInputGates now0 = ki_game_working_input_gates(&game, 0);
    KiWorkingInputGates now1 = ki_game_working_input_gates(&game, 1);
    expect_same_gates(&base0, &now0);
    expect_same_gates(&base1, &now1);
}

/* Ordinary native states reach a decision without unbound fields, except the
 * the winner's retreat distance (61f4). */
static void ordinary_states(void) {
    initialize();
    for (unsigned p = 0; p < 2; ++p) {
        KiWorkingInputGates g = ki_game_working_input_gates(&game, p);
        KiWorkingInputSelection s = ki_combat_input_select_raw(&g, p);
        assert(s.disposition == KI_WORKING_KEEP && s.decision_address == 0x88002938u);
    }
    /* Conditioned p2-bar1-finish values with live life: replace0 at0290c. */
    game.match_clock = 0x00090531u;
    game.combat.finish_committed = 43;
    KiWorkingInputGates g = ki_game_working_input_gates(&game, 1);
    KiWorkingInputSelection s = ki_combat_input_select_raw(&g, 1);
    assert(s.disposition == KI_WORKING_REPLACE && !s.replacement_word &&
           s.decision_address == 0x8800290cu);
    /* Zero life without danger replaces0 at028b8; in danger it continues. */
    game.combat.vitals[1].life_q8 = 0;
    game.combat.vitals[1].danger = 0;
    s = ki_combat_input_select_raw((g = ki_game_working_input_gates(&game, 1), &g), 1);
    assert(s.disposition == KI_WORKING_REPLACE && s.decision_address == 0x880028b8u);
    game.combat.vitals[1].danger = 17; /* 031a8 minimum 81-320/5. */
    s = ki_combat_input_select_raw((g = ki_game_working_input_gates(&game, 1), &g), 1);
    assert(s.disposition == KI_WORKING_REPLACE && s.decision_address == 0x8800290cu);
    /* Before any first-bar loss6229=0: round>=0x20 replaces0 at02948. */
    initialize();
    game.combat.round_ticks = 0x20;
    g = ki_game_working_input_gates(&game, 0);
    s = ki_combat_input_select_raw(&g, 0);
    assert(s.disposition == KI_WORKING_REPLACE && !s.replacement_word &&
           s.decision_address == 0x88002948u);
    /* After the guarded06e50/06e54 stores: loser replaces0 at02958; the
     * winner retreats (facing-relative) within C000 at0297c/02984. */
    game.combat.round_ticks = 111;
    game.combat.round_6229 = 111;
    game.combat.round_loser = 0;
    g = ki_game_working_input_gates(&game, 0);
    s = ki_combat_input_select_raw(&g, 0);
    assert(s.disposition == KI_WORKING_REPLACE && !s.replacement_word &&
           s.decision_address == 0x88002958u);
    g = ki_game_working_input_gates(&game, 1);
    s = ki_combat_input_select_raw(&g, 1);
    assert(s.disposition == KI_WORKING_REPLACE &&
           s.replacement_word == (game.simulation.fighters[1].facing < 0 ? 0x200u : 0x100u));
    game.simulation.separation_distance_q8 = 0xc001; /* Beyond C000: replace0. */
    g = ki_game_working_input_gates(&game, 1);
    s = ki_combat_input_select_raw(&g, 1);
    assert(s.disposition == KI_WORKING_REPLACE && !s.replacement_word &&
           s.decision_address == 0x88002970u);
}

/* 61f4: original00854/1a1e8 rounds sqrtf(dx*dx + dz*dz) in binary32. With
 * dz==0 that is exactly |dx| for every representable gap, so the live flat
 * producer equals the accepted original-arithmetic leaf; retention matches. */
static void distance(void) {
    volatile float d, square, root;
    fesetround(FE_TONEAREST);
    for (uint32_t i = 0; i < (1u << 24); ++i) {
        d = (float)i;
        square = d * d;
        root = sqrtf(square + 0.0f);
        assert((uint32_t)lrintf(root) == i);
    }
    unsigned agree = 0;
    static const int32_t x0s[] = {-24576, 0, 43008, 92160, -131072, 0x7fff00};
    for (unsigned a = 0; a < sizeof x0s / sizeof *x0s; ++a) {
        for (int32_t gap = -200000; gap <= 200000; gap += 997) {
            initialize();
            KiSimulation live = game.simulation, original = game.simulation;
            live.fighters[0].x_q8 = original.fighters[0].x_q8 = x0s[a];
            live.fighters[1].x_q8 = original.fighters[1].x_q8 = x0s[a] + gap;
            live.separation_distance_q8 = original.separation_distance_q8 = 0x1234;
            ki_simulation_axis(&live);
            original.stage = 0; /* 00854/1a1e8 read no stage; leaf admits0 only. */
            assert(ki_simulation_axis_original_flat(&original));
            assert(live.separation_distance_q8 == original.separation_distance_q8);
            ++agree;
        }
    }
    initialize();
    assert(game.simulation.stage ==
               KI1_STAGE_MOUNTAIN_TEMPLE && /* Actual original Glacius3 reset. */
           game.simulation.fighters[0].depth_q8 == game.simulation.fighters[1].depth_q8);
    assert(ki_game_working_input_gates(&game, 0).present & BIT(DISTANCE));
    game.simulation.fighters[1].depth_q8 += 1; /* dz!=0: live |dx| is not sqrtf. */
    assert(!(ki_game_working_input_gates(&game, 0).present & BIT(DISTANCE)));
    game.simulation.fighters[1].depth_q8 -= 1;
    game.simulation.separation_distance_q8 = -1;
    assert(!(ki_game_working_input_gates(&game, 1).present & BIT(DISTANCE)));
    game.simulation.separation_distance_q8 = 0x9000;
    for (unsigned stage = KI1_STAGE_CASTLE_ROOFTOP; stage <= KI1_STAGE_SKY_PLATFORM;
         ++stage) { /* Projected live axis differs. */
        game.simulation.stage = stage;
        assert(!(ki_game_working_input_gates(&game, 0).present & BIT(DISTANCE)));
    }
    game.simulation.stage = 3;
    assert(ki_game_working_input_gates(&game, 0).distance == 0x9000);
    printf("61f4: sqrt identity 0..2^24, %u live/original flat agreements\n", agree);
}

/* v64 appends raw6229 after the complete v63 payload; load restores it. */
static void codec(void) {
    enum { WIRE = 94912, PRIOR = 94532 };

    static uint8_t x[WIRE], y[WIRE];
    static KiGame restored;
    initialize();
    game.combat.round_6229 = 0x6f;
    assert(ki_game_save(&game, x, sizeof x) == WIRE);
    assert(x[4] == CHECKPOINT_VERSION && !x[5] && !x[6] && !x[7]);
    assert(x[PRIOR] == 0x6f && !x[PRIOR + 1] && !x[PRIOR + 2] && !x[PRIOR + 3]);
    assert(ki_game_load(&restored, x, WIRE) && restored.combat.round_6229 == 0x6f);
    assert(ki_game_save(&restored, y, sizeof y) == WIRE && !memcmp(x, y, WIRE));
    game.combat.round_6229 = 0;
    assert(ki_game_save(&game, y, sizeof y) == WIRE);
    assert(!memcmp(x + 16, y + 16, PRIOR - 16) &&
           !y[PRIOR]); /* Only the appended field (and digest) differ. */
}

static void corpus_line(const char *line, unsigned *decided, unsigned *missing,
                        unsigned missing_by[KI_WORKING_GATE_COUNT]) {
    unsigned gp, f[12], word, aux, stop, replaced, stored, cleared, saved, count;
    long distance, facing;
    int used = 0;
    int n =
        sscanf(line, "S %u %u %u %u %u %u %ld %u %u %u %u %u %ld %u %u %u %u %u %u %u %u%n", &gp,
               &f[0], &f[1], &f[2], &f[3], &f[4], &distance, &f[6], &f[7], &f[8], &f[9], &f[10],
               &facing, &word, &aux, &stop, &replaced, &stored, &cleared, &saved, &count, &used);
    assert(n == 21 && gp < 2 && count <= 12 && stop == 0x88002994u);
    assert(facing == 2 || facing == -2);
    unsigned reads[12];
    const char *cursor = line + used;
    for (unsigned i = 0; i < count; ++i) {
        char *end;
        reads[i] = (unsigned)strtoul(cursor, &end, 10);
        cursor = end;
    }

    initialize();
    game.cpu_ai_state.reserved[8] = (uint8_t)f[0];
    game.match_clock = f[1];
    game.combat.vitals[gp].life_q8 = f[2];
    game.combat.vitals[gp ^ 1u].life_q8 = f[2] ? 0 : 0x7800; /* Other slot ignored. */
    game.combat.vitals[gp].danger = f[3];
    game.combat.vitals[gp ^ 1u].danger = f[3] ? 0 : 0x2b;
    game.combat.boss_death_ticks = (uint16_t)f[4];
    game.combat.finish_committed = f[6];
    game.combat.finishing.result_ticks = (uint8_t)f[7];
    game.combat.round_ticks = f[8];
    game.combat.round_6229 = (uint8_t)f[9];
    game.combat.round_loser = f[10];
    game.simulation.fighters[gp].facing = facing < 0 ? -1 : 1;
    game.simulation.fighters[gp ^ 1u].facing = facing < 0 ? 1 : -1;
    /* Unbound originals have no native owner to write; they must stay absent. */
    game.simulation.separation_distance_q8 = (int32_t)distance;

    KiWorkingInputGates g = ki_game_working_input_gates(&game, gp);
    assert(g.present == bound);
    KiWorkingInputSelection s = ki_combat_input_select_raw(&g, gp);
    unsigned first_absent = count;
    for (unsigned i = 0; i < count && first_absent == count; ++i) {
        if (!(bound & (1u << reads[i]))) {
            first_absent = i;
        }
    }
    if (first_absent == count) {
        assert(s.disposition == (replaced ? KI_WORKING_REPLACE : KI_WORKING_KEEP));
        assert(!replaced || s.replacement_word == stored);
        assert(cleared == (replaced && !stored));
        assert(s.read_count == count);
        for (unsigned i = 0; i < count; ++i) {
            assert(s.reads[i] == reads[i]);
        }
        ++*decided;
    } else {
        assert(s.disposition == KI_WORKING_MISSING && s.missing == reads[first_absent]);
        assert(s.read_count == first_absent + 1);
        for (unsigned i = 0; i <= first_absent; ++i) {
            assert(s.reads[i] == reads[i]);
        }
        ++*missing;
        ++missing_by[reads[first_absent]];
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    owners();
    isolation();
    ordinary_states();
    codec();
    distance();
    FILE *file = fopen(argv[1], "r");
    assert(file);
    static char line[512];
    unsigned decided = 0, missing = 0, missing_by[KI_WORKING_GATE_COUNT] = {0};
    while (fgets(line, sizeof line, file)) {
        if (line[0] == 'S') {
            corpus_line(line, &decided, &missing, missing_by);
        }
    }
    fclose(file);
    assert(decided && !missing);
    (void)missing_by;
    printf("working gates: %u original contexts decided through all twelve bound owners; "
           "owners/isolation/ordinary states/codec/61f4 pass\n",
           decided);
    return 0;
}
