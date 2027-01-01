/* Selected raw A5 source prefix, retaining legacy lifecycle behavior.
 * Source-only contexts do not accept F4 or the whole earlier actor loop. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    KiGame *game;
    unsigned player, early;
    int old_a5;
} Probe;

static uint32_t random_draw(void *context) {
    (void)context;
    assert(0 && "no A5 RNG");
    return 0;
}

static void order(void *context, unsigned player, unsigned front) {
    (void)context;
    (void)player;
    (void)front;
    assert(0 && "no A5 painter");
}

static void early_sound(void *context, const KiSoundEvent *event) {
    Probe *p = context;
    assert(event->side == p->player && event->source == (p->early ? 0x880029f0u : 0x880029ccu));
    assert(p->game->simulation.fighters[p->player].recovery_protection == p->old_a5);
    assert(!p->game->combat.commands[p->player].body_clip_mode &&
           !p->game->combat.commands[p->player].body_clip);
    assert(!p->game->combat.commands[p->player].ultra_score_ticks);
    ++p->early;
}

static void initialize(KiGame *g, unsigned p) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, 0));
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
    g->combat.announcer.music_flags = 15;
    g->simulation.fighters[p].motion_controls = false;
    g->simulation.fighters[p].combat_lock = true;
    g->simulation.fighters[p].velocity_y_q8 = g->simulation.fighters[p].gravity = 0;
    g->simulation.fighters[p].boundary_hold = 12;
    g->combat.jump_gate[p] = 12;
    g->combat.commands[p].stun_cooldown = 12;
    g->combat.players[p] = (KiCombatState){
        .active = 1, .script = 0x8806cb3cu, .flags = 2, .group = 28, .frame = 3, .timer_q8 = 65536};
}

static KiCombatHooks hooks(KiGame *g, unsigned p, Probe *q, KiCombatAiHintHooks *ai,
                           KiCombatRawActorHooks *raw) {
    *q = (Probe){.game = g, .player = p, .old_a5 = g->simulation.fighters[p].recovery_protection};
    *ai = (KiCombatAiHintHooks){.shared = &g->cpu_ai_state.hints,
                                .random = random_draw,
                                .random_context = q,
                                .action = ki_cpu_ai_hint_action_to,
                                .opcode60 = ki_cpu_ai_hint_opcode60,
                                .read_byte = ki_cpu_ai_data_read_byte};
    *raw = (KiCombatRawActorHooks){.slots = 1u << p, .frame_clock = 0xbeef};
    return (KiCombatHooks){.context = q,
                           .order = order,
                           .ai_hints = ai,
                           .raw_actors = raw,
                           .finishing_locks = &g->cpu_ai_state.reserved[8],
                           .match_clock = &g->match_clock};
}

static void before(KiGame *g, unsigned p, KiCombatHooks *h) {
    KiInput input[2] = {{0}};
    KiCombatActorContext actor = {.runtime = &g->combat, .hooks = h, .input = input};
    actor_before(&actor, &g->simulation, p);
}

static void corpus(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    unsigned p, old, expected, count = 0;
    while (fscanf(file, "%u %u %u", &p, &old, &expected) == 3) {
        KiGame g, legacy_game;
        initialize(&g, p);
        g.simulation.fighters[p].recovery_protection = (int32_t)old;
        legacy_game = g;
        Probe q;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        KiCombatHooks h = hooks(&g, p, &q, &ai, &raw);
        before(&g, p, &h);
        assert(g.simulation.fighters[p].recovery_protection == (int32_t)expected &&
               !raw.results[p].status);
        assert(g.simulation.fighters[p].boundary_hold == 11 && g.combat.jump_gate[p] == 11);
        Probe lq;
        KiCombatAiHintHooks lai;
        KiCombatRawActorHooks lraw;
        KiCombatHooks lh = hooks(&legacy_game, p, &lq, &lai, &lraw);
        lh.raw_actors = NULL;
        before(&legacy_game, p, &lh);
        assert(legacy_game.simulation.fighters[p].recovery_protection == (int32_t)expected);
        ++count;
    }
    assert(feof(file) && !ferror(file) && count == 512);
    fclose(file);
}

static void observers(unsigned p) {
    KiGame g;
    initialize(&g, p);
    g.simulation.fighters[p].recovery_protection = 17;
    g.combat.announcer.music_flags = 0;
    g.combat.vitals[p].life_q8 = 0x2000;
    g.combat.vitals[p].second_bar = 1;
    g.combat.commands[p].body_clip_mode = 255;
    g.combat.commands[p].body_clip = 0x1234;
    Probe q;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    KiCombatHooks h = hooks(&g, p, &q, &ai, &raw);
    h.sound = early_sound;
    h.sound_context = &q;
    before(&g, p, &h);
    assert(q.early == 2 && g.simulation.fighters[p].recovery_protection == 15);
    initialize(&g, p);
    g.simulation.fighters[p].recovery_protection = 256;
    g.combat.announcer.music_flags = 0;
    g.combat.vitals[p].life_q8 = 0x2000;
    g.combat.vitals[p].second_bar = 1;
    h = hooks(&g, p, &q, &ai, &raw);
    h.sound = early_sound;
    h.sound_context = &q;
    before(&g, p, &h);
    assert(q.early == 2 && raw.results[p].status == KI_RAW_ACTOR_UNSUPPORTED &&
           raw.results[p].source_address == 0x88002c58u &&
           g.simulation.fighters[p].recovery_protection == 256);
    initialize(&g, p);
    g.simulation.fighters[p].recovery_protection = 17;
    g.combat.vitals[p].life_q8 = 0;
    g.combat.vitals[p].second_bar = 1;
    g.combat.vitals[p].danger = 43;
    g.combat.vitals[p].danger_ticks = 72;
    g.combat.commands[p].finish = 1;
    h = hooks(&g, p, &q, &ai, &raw);
    KiGame legacy_game = g;
    before(&g, p, &h);
    assert(g.simulation.fighters[p].recovery_protection == 224 &&
           g.combat.commands[p].invulnerability == 128);
    Probe lq;
    KiCombatAiHintHooks lai;
    KiCombatRawActorHooks lraw;
    KiCombatHooks lh = hooks(&legacy_game, p, &lq, &lai, &lraw);
    lh.raw_actors = NULL;
    before(&legacy_game, p, &lh);
    assert(legacy_game.simulation.fighters[p].recovery_protection ==
           222); /* Historical default unchanged. */
}

static void invalid(unsigned p) {
    static const int32_t values[] = {-1, 256, INT32_MIN, INT32_MAX};
    for (unsigned i = 0; i < sizeof values / sizeof *values; ++i) {
        KiGame g, before_;
        initialize(&g, p);
        g.simulation.fighters[p].recovery_protection = values[i];
        g.combat.commands[p].ultra_score_ticks = 7;
        g.combat.commands[p].invulnerability = 7;
        g.combat.floor_refresh[p] = 12;
        g.combat.players[p].flags |= 32;
        g.combat.commands[p].attack_class = 19;
        before_ = g;
        Probe q;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        KiCombatHooks h = hooks(&g, p, &q, &ai, &raw);
        before(&g, p, &h);
        assert(raw.results[p].status == KI_RAW_ACTOR_UNSUPPORTED &&
               raw.results[p].source_address == 0x88002c58u);
        before_.combat.floor_refresh[p] = 11;
        before_.combat.commands[p].invulnerability = 6;
        assert(!memcmp(&g, &before_, sizeof g)); /* No score/DD/DE/46/deferred/lifecycle. */
    }
}

static void actual(const uint8_t *bank, unsigned p, bool invalid_) {
    KiGame g, resumed, other;
    initialize(&g, p);
    initialize(&other, 1 - p);
    g.simulation.fighters[p].recovery_protection = invalid_ ? 256 : 17;
    g.simulation.fighters[p].elevation_q8 = g.simulation.fighters[p].shadow_height_q8 = 5000;
    if (invalid_) {
        g.simulation.fighters[p].velocity_y_q8 =
            -2048; /* Physics would change height if reached. */
    }
    uint8_t wire[KI_GAME_STATE_CAPACITY], a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&g, wire, sizeof wire);
    assert(n == 94912 && ki_game_load(&resumed, wire, n));
    for (unsigned copy = 0; copy < 2; ++copy) {
        KiGame *run = copy ? &resumed : &g;
        unsigned tick = run->simulation.tick, clock = run->match_clock,
                 age = run->combat.players[p].age;
        unsigned counter = run->clock_counter, half = run->clock_half;
        unsigned cursor = run->combat.input.cursor;
        KiHudState hud = run->hud;
        KiCombatState later = run->combat.players[1 - p];
        Probe q;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        (void)hooks(run, p, &q, &ai, &raw);
        uint8_t span[14] = {0};
        span[p * 4 + 1] = 3;
        span[p * 4 + 3] = 0x80;
        assert(ki_game_step_raw_actors(run, bank, tick, span, NULL, NULL, NULL, NULL, NULL, &ai,
                                       &raw) == !invalid_);
        assert(run->combat.input.samples[p][cursor] == 0x80000300u);
        assert(run->simulation.fighters[p].recovery_protection == (invalid_ ? 256 : 15));
        assert(raw.results[p].status ==
               (invalid_ ? KI_RAW_ACTOR_UNSUPPORTED : KI_RAW_ACTOR_COMPLETE));
        if (invalid_) {
            assert(raw.results[p].source_address == 0x88002c58u && !raw.results[p].vm_calls);
            assert(run->simulation.tick == tick && run->match_clock == clock &&
                   run->clock_counter == counter && run->clock_half == half &&
                   run->combat.players[p].age == age && !memcmp(&hud, &run->hud, sizeof hud));
            assert(run->simulation.fighters[p].boundary_hold == 12 &&
                   run->combat.jump_gate[p] == 12 &&
                   run->simulation.fighters[p].elevation_q8 == 5000);
            if (!p) {
                assert(!memcmp(&later, &run->combat.players[1 - p], sizeof later));
            }
        } else {
            assert(raw.results[p].vm_calls == 1 && run->combat.players[p].age == age + 1);
        }
        if (!copy) {
            KiTickInput neutral = {0};
            assert(ki_game_step(&other, bank, &neutral));
        }
    }
    assert(ki_game_save(&g, a, sizeof a) == n && ki_game_save(&resumed, b, sizeof b) == n &&
           !memcmp(a, b, n));
}

static KiWorkingInputGates fall_gates(void *context, unsigned player) {
    Probe *q = context;
    return ki_game_working_input_gates(q->game, player);
}

static void impact_position(void *context, const KiSimulation *s, unsigned p, unsigned flags) {
    (void)flags;
    const KiFighter *f = &s->fighters[p];
    const KiFighter *before = &s->prior_fighters[p];
    assert(f->x_q8 - before->x_q8 == (p ? 700 : -699));
    assert(f->depth_q8 - before->depth_q8 == (p ? -295 : 296));
    assert(f->impact_speed_q8 == 762);
    *(unsigned *)context |= 1u << p;
}

/* An airborne fighter can start beyond the edge after body separation.
 * A returning impulse must consume that overhang before the 020E0 clip. */
static void airborne_edge_impact(void) {
    KiSimulation s;
    ki_simulation_reset(&s);
    s.defer_finalize = true;
    s.body_push_disabled = true;
    KiFighter *f = &s.fighters[1];
    f->character = KI_CHARACTER_JAGO;
    f->combat_lock = true;
    f->animation = KI_ANIM_JUMP;
    f->elevation_q8 = 32 * 256;
    f->airborne = true;
    int edge = s.target_x_q8 + 128 * 256;
    f->x_q8 = edge + 64;
    f->impact_impulse_q8 = 128;
    f->impact_direction = -1;
    for (unsigned p = 0; p < 2; ++p) {
        s.prior_fighters[p] = s.fighters[p];
    }
    KiInput input[2] = {0};
    assert(ki_simulation_tick_observed(&s, input, NULL, NULL, NULL, NULL, NULL, false, NULL));
    assert(f->x_q8 == edge - 64 && !f->boundary_hold);
}

static void desert_impact(void) {
    KiSimulation s;
    ki_simulation_reset(&s);
    s.stage = KI1_STAGE_DESERT_ROOFTOP;
    s.mirror_depth = true;
    s.defer_finalize = true;
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *f = &s.fighters[p];
        f->combat_lock = true;
        f->impact_speed_q8 = 765;
        f->impact_decay_q8 = 3;
        f->impact_axis_x = p ? 234 : -234;
        f->impact_axis_z = p ? -99 : 99;
        s.prior_fighters[p] = *f;
    }
    unsigned seen = 0;
    KiActorWorkHooks work = {.context = &seen, .movement = impact_position};
    KiInput input[2] = {0};
    assert(ki_simulation_tick_observed(&s, input, NULL, NULL, NULL, NULL, NULL, false, &work));
    assert(seen == 3);
}

static uint32_t jump_draw(void *context) {
    ++*(unsigned *)context;
    return 0;
}

static void coliseum_jump(void) {
    for (unsigned p = 0; p < 2; ++p) {
        KiGame game;
        initialize(&game, p);
        Probe q;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        KiCombatHooks h = hooks(&game, p, &q, &ai, &raw);
        h.working_gates = fall_gates;
        h.working_input14 = game.cpu_ai_output;
        unsigned draws = 0;
        ai.random = jump_draw;
        ai.random_context = &draws;
        raw.slots = 0;
        game.simulation.stage = KI1_STAGE_COLISEUM;
        game.combat.round_ticks = 67;
        game.combat.round_6229 = 1;
        game.combat.freeze_ticks = p;
        prepare_after_history(&game.combat, &h, &game.simulation);
        assert(game.simulation.stage_zoom_ticks == 67 && game.simulation.stage_zoom_hold == 1);
        game.combat.freeze_ticks = 0;
        KiFighter *f = &game.simulation.fighters[p];
        f->character = KI_CHARACTER_EYEDOL;
        f->forced_control = false;
        f->facing = p ? -1 : 1;
        f->motion_controls = true;
        f->combat_lock = false;
        f->action_mask = 64;
        game.combat.commands[p].action_tick = 123;
        KiInput inputs[2] = {0};
        inputs[p] = (KiInput){.up = true, .direction = f->facing};
        KiCombatActorContext actor = {.runtime = &game.combat, .hooks = &h, .input = inputs};
        assert(actor_free_jump(&actor, &game.simulation, p, &inputs[p]));
        assert(draws == 1 && game.combat.commands[p].action == 15);
        assert(game.combat.commands[p].action_tick == 123 && f->action_mask == 63);
        f->velocity_y_q8 = -1536;
        assert(actor_post_vertical(&actor, &game.simulation, p, f->elevation_q8) ==
               KI_ACTOR_PHASE_CONTINUE);
        assert(f->velocity_y_q8 == 0);
    }
}

static void fall_before_second_actor(void) {
    KiGame game;
    initialize(&game, 1);
    Probe q;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    KiCombatHooks h = hooks(&game, 1, &q, &ai, &raw);
    h.working_gates = fall_gates;
    h.working_input14 = game.cpu_ai_output;
    game.match_clock = 1;
    game.simulation.stage = KI1_STAGE_CASTLE_ROOFTOP;
    game.simulation.stage_fall_ticks = 1;
    game.simulation.stage_fall_player = 0;
    game.combat.danger_lock = 77;
    KiInput input[2] = {{0}, {.direction = 1}};
    KiCombatActorContext actor = {.runtime = &game.combat, .hooks = &h, .input = input};
    actor_before(&actor, &game.simulation, 1);
    assert(actor.working[1].selection.decision_address == 0x8800290cu);
    assert(game.combat.finish_committed == 1 && game.combat.danger_lock == 1);
    assert(!input[1].direction);
}

int main(int argc, char **argv) {
    airborne_edge_impact();
    desert_impact();
    coliseum_jump();
    fall_before_second_actor();
    assert(argc == 3);
    corpus(argv[1]);
    FILE *file = fopen(argv[2], "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long n = ftell(file);
    assert(n > 0);
    rewind(file);
    uint8_t *bank = malloc((size_t)n);
    assert(bank && fread(bank, 1, (size_t)n, file) == (size_t)n);
    fclose(file);
    for (unsigned p = 0; p < 2; ++p) {
        observers(p);
        invalid(p);
        actual(bank, p, false);
        actual(bank, p, true);
    }
    free(bank);
    puts("PASS512originalA5cases/bothslots/earlynotice/fresh224/legacy/no-double/unsupported/game/"
         "codec");
    return 0;
}
