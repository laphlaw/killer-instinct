/* Source-conditioned BF0 paths and exact prefix stops; no natural tick claim. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>
#include <stdlib.h>

static uint32_t random_draw(void *context) {
    (void)context;
    assert(0 && "unexpected draw");
    return 0;
}

static void order(void *context, unsigned player, unsigned front) {
    (void)context;
    (void)player;
    (void)front;
    assert(0 && "BF0 must not insert painter");
}

static void initialize(KiGame *g, unsigned p) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, 0));
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
    KiFighter *f = &g->simulation.fighters[p];
    f->script_rate = 208; /* Explicit source625D=0 rate; no legacy zero fallback. */
    f->motion_controls = false;
    f->combat_lock = true;
    f->action_visual = true;
    f->elevation_q8 = f->shadow_height_q8 = 5000;
    f->velocity_y_q8 = 0;
    f->gravity = 0;
    g->combat.players[p] = (KiCombatState){
        .active = 1, .script = 0x8806cb3cu, .group = 28, .frame = 3, .timer_q8 = 65536, .age = 10};
    g->combat.commands[p].action_tick = 0x2345;
    g->combat.commands[1 - p].received_metadata = 77;
}

static KiCombatHooks hooks(KiGame *g, unsigned p, KiCombatAiHintHooks *ai,
                           KiCombatRawActorHooks *raw) {
    *ai = (KiCombatAiHintHooks){.shared = &g->cpu_ai_state.hints,
                                .random = random_draw,
                                .action = ki_cpu_ai_hint_action_to,
                                .opcode60 = ki_cpu_ai_hint_opcode60,
                                .read_byte = ki_cpu_ai_data_read_byte};
    *raw = (KiCombatRawActorHooks){.slots = 1u << p, .frame_clock = 0xbeef};
    return (KiCombatHooks){.order = order, .ai_hints = ai, .raw_actors = raw};
}

static void corpus(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    unsigned p, round, mask, source, kind, held, ticks, flags, raw2e, finish, result, word, release,
        pending, char_, target, finalguard, final2e, count = 0;
    while (fscanf(file, "%u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u", &p, &round, &mask,
                  &source, &kind, &held, &ticks, &flags, &raw2e, &finish, &result, &word, &release,
                  &pending, &char_, &target, &finalguard, &final2e) == 18) {
        KiGame g, before;
        initialize(&g, p);
        KiFighter *f = &g.simulation.fighters[p];
        f->character = char_ == 11 ? KI_CHARACTER_EYEDOL : KI_CHARACTER_SABREWULF;
        f->action_mask = (uint16_t)mask;
        f->command_mask = (uint16_t)(mask >> 16);
        f->reaction_landing = (raw2e & 1) != 0;
        f->guard_interrupt = (raw2e & 2) != 0;
        KiGuardState *guard = &g.combat.guards[p];
        guard->source = source;
        guard->kind = kind;
        guard->held_source = held;
        guard->ticks = ticks;
        guard->source_air = 0x5a;
        guard->selection = 7;
        guard->guard_class = 9;
        g.combat.round_ticks = round | 0x1200u;
        g.combat.players[p].flags = flags;
        g.combat.commands[p].finish = (uint8_t)finish;
        g.combat.finishing.result_ticks = (uint8_t)result;
        g.combat.input.held[p] = (uint16_t)word;
        g.combat.input.pressed[p] = (uint16_t)(word >> 16);
        g.combat.input.released[p] = (uint16_t)release;
        g.combat.commands[p].pending = (uint8_t)pending;
        before = g;
        uint32_t stop = raw_actor_guard_input(&g.combat, &g.simulation, p);
        assert((stop ? stop : 0x8800384cu) == target);
        before.combat.guards[p].source = finalguard & 255u;
        before.combat.guards[p].kind = (finalguard >> 8) & 255u;
        before.combat.guards[p].held_source = (finalguard >> 16) & 255u;
        before.combat.guards[p].ticks = finalguard >> 24;
        before.simulation.fighters[p].reaction_landing = (final2e & 1) != 0;
        before.simulation.fighters[p].guard_interrupt = (final2e & 2) != 0;
        assert(!memcmp(&g, &before, sizeof g));
        ++count;
    }
    assert(feof(file) && !ferror(file) && count == 9072);
    fclose(file);
    printf("PASS %u original-word BF0 comparison cases\n", count);
}

/* Compare the complete byte domains at 03568 with the same transition
 * checked against both original images by the field contract audit. */
static void guard_countdown(unsigned p) {
    KiGame g;
    initialize(&g, p);
    g.combat.players[p].flags = 4;
    KiGuardState *guard = &g.combat.guards[p];
    for (unsigned round = 0; round < 256; ++round) {
        g.combat.round_ticks = 0x1200u | round;
        for (unsigned ticks = 0; ticks < 256; ++ticks) {
            *guard = (KiGuardState){
                .source = 3, .held_source = 4, .kind = 5, .ticks = ticks, .source_air = 1};
            assert(!raw_actor_guard_input(&g.combat, &g.simulation, p));
            bool expired = round <= 32 && ticks <= 1;
            assert(guard->ticks == ticks - (round <= 32 && ticks != 0));
            assert(guard->source == (expired ? 0u : 3u));
            assert(guard->held_source == (expired ? 0u : 4u));
            assert(guard->kind == (expired ? 0u : 5u));
            assert(guard->source_air == 1);
        }
    }
}

static void guard_group(unsigned p) {
    KiGame g;
    assert(ki_game_reset_players(&g, KI_CHARACTER_COMBO, KI_CHARACTER_COMBO, 0));
    KiFighter *f = &g.simulation.fighters[p];
    g.combat.guards[p] = (KiGuardState){.source = 2 - p, .kind = 5, .selection = 255};
    g.combat.base_group[p] = 1;
    KiInput input = {.direction = -f->facing};
    assert(actor_guard_select(&g.combat, NULL, &g.simulation, p, &input, false));
    assert(g.combat.base_group[p] == g.combat.players[p].group && g.combat.base_group[p] != 1);
}

static void phase(unsigned p) {
    for (unsigned branch = 0; branch < 3; ++branch) {
        bool expired = branch == 1, bypass = branch == 2;
        KiGame g, before;
        initialize(&g, p);
        g.combat.round_ticks = expired ? 0x1221 : 0x1220;
        g.combat.guards[p] = (KiGuardState){.source = 1,
                                            .kind = 7,
                                            .held_source = 9,
                                            .ticks = bypass ? 2u : 1u,
                                            .selection = 6,
                                            .guard_class = 4,
                                            .source_air = 1};
        g.combat.players[p].flags = 6; /* Source-proved bypass if source remains. */
        g.combat.input.held[p] = expired ? 0xffff : 0x300; /* Opposing directions remain raw. */
        g.combat.input.pressed[p] = expired ? 0xffff : 0x8000;
        g.combat.input.released[p] = expired ? 0xffff : 0x8000;
        g.combat.commands[p].pending = expired ? 37 : 0;
        before = g;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        KiCombatHooks h = hooks(&g, p, &ai, &raw);
        KiInput input = {.down = true,
                         .attacks = 63,
                         .pressed_attacks = 63}; /* Deliberately contradictory normalized view. */
        KiRawActorPhaseResult r =
            ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
        assert(r.status == KI_RAW_ACTOR_COMPLETE && r.source_address == 0x88003854u &&
               r.vm_calls == 1 && !r.landed && r.direct.status == KI_RAW_DIRECT_EMPTY);
        assert(g.combat.players[p].age == before.combat.players[p].age + 1);
        assert(g.combat.commands[p].action_tick == 0x2345 &&
               g.combat.commands[1 - p].received_metadata == 77);
        assert(!memcmp(&g.combat.input, &before.combat.input, sizeof g.combat.input));
        if (expired) {
            assert(
                !memcmp(&g.combat.guards[p], &before.combat.guards[p], sizeof g.combat.guards[p]));
        } else if (bypass) {
            before.combat.guards[p].ticks = 1;
            assert(
                !memcmp(&g.combat.guards[p], &before.combat.guards[p], sizeof g.combat.guards[p]));
        } else {
            assert(!g.combat.guards[p].source && !g.combat.guards[p].kind &&
                   !g.combat.guards[p].held_source && !g.combat.guards[p].ticks &&
                   g.combat.guards[p].source_air == 1);
        }
    }
    /* Valid countdown effects precede unsupported threat read; no VM/action recovery. */
    KiGame g, before;
    initialize(&g, p);
    g.combat.guards[p] = (KiGuardState){.source = 1, .kind = 7, .held_source = 9, .ticks = 2};
    before = g;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    KiCombatHooks h = hooks(&g, p, &ai, &raw);
    KiInput input = {0};
    KiRawActorPhaseResult r =
        ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
    before.combat.guards[p].ticks = 1;
    assert(r.status == KI_RAW_ACTOR_UNSUPPORTED && r.source_address == 0x880035f0u && !r.vm_calls);
    assert(!memcmp(&g, &before, sizeof g));
    /* Source PC20, not native active bookkeeping, admits the reached VM. */
    initialize(&g, p);
    g.combat.players[p].active = 0;
    g.combat.players[p].script = 0x8806cb3au;
    g.combat.players[p].timer_q8 = 0;
    h = hooks(&g, p, &ai, &raw);
    r = ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
    assert(r.status == KI_RAW_ACTOR_COMPLETE && r.vm_calls == 1 && g.combat.players[p].age == 11 &&
           g.combat.players[p].script == 0x8806cb3cu && g.combat.players[p].frame == 3);
    initialize(&g, p);
    g.combat.players[p].active = 0;
    g.combat.players[p].script = 0;
    h = hooks(&g, p, &ai, &raw);
    r = ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
    assert(r.status == KI_RAW_ACTOR_UNSUPPORTED && r.source_address == 0x8800384cu &&
           r.vm_calls == 1 && r.vm_error == 0x88006678u && g.combat.players[p].age == 11);
}

static void actual(const uint8_t *bank, unsigned p, bool stop) {
    KiGame g, resumed, other;
    initialize(&g, p);
    initialize(&other, 1 - p);
    g.combat.guards[p] =
        (KiGuardState){.source = stop ? 1u : 0u, .kind = 7, .held_source = 9, .ticks = 2};
    g.combat.commands[1 - p].invulnerability = 7;
    uint8_t wire[KI_GAME_STATE_CAPACITY], a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&g, wire, sizeof wire);
    assert(n == 94912 && ki_game_load(&resumed, wire, n));
    unsigned cursor = g.combat.input.cursor;
    for (unsigned copy = 0; copy < 2; ++copy) {
        KiGame *run = copy ? &resumed : &g;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        (void)hooks(run, p, &ai, &raw);
        uint8_t span[14] = {0};
        span[p * 4 + 1] = 3;
        span[p * 4 + 3] = 0x80; /* 80000300, opposing directions. */
        unsigned tick = run->simulation.tick, age = run->combat.players[p].age;
        KiCombatState next = run->combat.players[1 - p];
        unsigned result = run->combat.finishing.result_ticks;
        unsigned clock = run->match_clock, counter = run->clock_counter, half = run->clock_half;
        KiHudState hud = run->hud;
        assert(ki_game_step_raw_actors(run, bank, tick, span, NULL, NULL, NULL, NULL, NULL, &ai,
                                       &raw) == !stop);
        assert(raw.results[p].status == (stop ? KI_RAW_ACTOR_UNSUPPORTED : KI_RAW_ACTOR_COMPLETE));
        assert(raw.results[p].source_address == (stop ? 0x880035f0u : 0x88003854u));
        assert(raw.results[p].vm_calls == !stop && run->combat.guards[p].ticks == 1);
        assert(run->combat.input.samples[p][cursor] == 0x80000300u);
        assert(run->combat.commands[p].action_tick == 0x2345);
        if (stop) {
            assert(run->simulation.tick == tick && run->combat.players[p].age == age);
            assert(run->combat.finishing.result_ticks == result);
            assert(run->match_clock == clock && run->clock_counter == counter &&
                   run->clock_half == half && !memcmp(&hud, &run->hud, sizeof hud));
            if (!p) {
                assert(!memcmp(&next, &run->combat.players[1 - p], sizeof next) &&
                       run->combat.commands[1 - p].invulnerability == 7);
            }
        }
        if (!copy) {
            KiTickInput neutral = {0};
            assert(ki_game_step(&other, bank, &neutral));
        }
    }
    assert(ki_game_save(&g, a, sizeof a) == n && ki_game_save(&resumed, b, sizeof b) == n &&
           !memcmp(a, b, n));
}

int main(int argc, char **argv) {
    assert(argc == 3);
    corpus(argv[1]);
    FILE *file = fopen(argv[2], "rb");
    assert(file);
    assert(!fseek(file, 0, SEEK_END));
    long n = ftell(file);
    assert(n > 0);
    rewind(file);
    uint8_t *bank = malloc((size_t)n);
    assert(bank && fread(bank, 1, (size_t)n, file) == (size_t)n);
    fclose(file);
    for (unsigned p = 0; p < 2; ++p) {
        guard_countdown(p);
        guard_group(p);
        phase(p);
        actual(bank, p, false);
        actual(bank, p, true);
    }
    free(bank);
    puts("PASS BF0 both-slot actual phase, raw controls, partial stop, codec/interleaving");
    return 0;
}
