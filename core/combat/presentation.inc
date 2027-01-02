/* Combo awards, announcer clocks, cinematic streams and stage-fall presentation.
 * Private implementation included by ../combat.c; do not compile separately. */

/* 02ed8/02f74 and07128: latch the attacker count before reaction cleanup.
 * This is distinct from the lifetime hit total and the victim damage chain. */
static void queue_combo_result(KiCombatRuntime *runtime, unsigned player, unsigned count) {
    KiActorCommands *commands = &runtime->commands[player];
    KiVitalState *vitals = &runtime->vitals[player];
    runtime->announcer.timer[player] = 160;
    runtime->announcer.count[player] = count;
    unsigned amount = vitals->score - commands->combo_score_base;
    /* 02f74/03004 and the original halfword table at02fe4. */
    if (count != 99) {
        static const uint16_t bonuses[] = {0,    0,    0,    3000,  4000,  5000,  6000,
                                           7000, 8000, 9000, 10000, 15000, 20000, 25000};
        if ((int32_t)amount < 15000) {
            unsigned bonus = bonuses[count < 13 ? count : 13];
            amount += bonus;
            vitals->score += bonus;
        }
        unsigned hits = count >= 100 ? count - 100 : count;
        if (hits >= commands->best_combo) {
            commands->best_combo = hits;
            if (amount > runtime->announcer.best_combo_amount[player]) {
                runtime->announcer.best_combo_amount[player] = amount;
            }
        }
    }
    runtime->announcer.bonus[player] = amount;
}

/* Out of line, as before the interpreter was split into inline parts. */
static __attribute__((noinline)) void announce_combo(KiCombatRuntime *runtime, unsigned attacker) {
    unsigned count = runtime->commands[attacker].hits;
    if (count >= 3) {
        queue_combo_result(runtime, attacker, count);
    }
}

static void recover_combo_stun(KiVitalState *vitals) {
    unsigned recovered_ticks = (uint32_t)(int32_t)(int16_t)vitals->danger_ticks >> 1;
    vitals->danger_ticks = recovered_ticks < 150
                               ? recovered_ticks
                               : 150; /* 02efc/071c0: signed load, logical shift. */
}

/* 0d8f0 and0271c: disk streams are immutable host assets; preserve their
 * original cursor, countdown and first-chunk resource replacement. */
static bool cinematic_load(KiCombatRuntime *runtime, const KiSimulation *simulation,
                           unsigned player, unsigned index) {
    if (index >= 25) {
        return false;
    }
    const KiCinematic *definition = &ki_cinematics[simulation->fighters[player].character][index];
    if (index == 13 && definition->sector && !definition->sectors) {
        /* 0d910–0d918 records the sector before returning for Eyedol's empty fall stream. */
        runtime->finishing.cinematic[player].sector = definition->sector;
        return true;
    }
    if (!definition->body.body_rle) {
        return false;
    }
    /* D928..D954 samples this actor's +40 once at stream setup. */
    unsigned rate = simulation->fighters[player].motion_rate < 256 ? 30 : 60;
    runtime->finishing.cinematic[player] =
        (KiCinematicState){definition->sector, definition->sectors, 1, rate, index};
    return true;
}

bool ki_combat_begin_timeout(KiCombatRuntime *runtime, const KiSimulation *simulation,
                             unsigned winner, KiSoundSink sound, void *context) {
    KiFinishingState *finish = &runtime->finishing;
    if (winner > 2 || finish->result_owner) {
        return false;
    }
    unsigned loser = winner == 1 ? 0 : 1;
    unsigned other = loser ^ 1;
    unsigned other_index = winner == 2 ? 9 : 0;
    if (!ki_cinematics[simulation->fighters[loser].character][9].body.body_rle ||
        !ki_cinematics[simulation->fighters[other].character][other_index].body.body_rle) {
        return false;
    }

    /* 0225C clears the full 6228 word in the delay slot before BF04. */
    runtime->round_ticks = 0;
    runtime->round_6229 = 0;
    runtime->round_loser = 0;
    runtime->announcer.suppression = 0;

    /* BFBC–C008 and 06F5C–06FF8: DA88 is stream 9, DA30 is stream 0. */
    runtime->result_mode = winner == 2 ? KI_RESULT_TIMEOUT_DRAW : KI_RESULT_TIMEOUT;
    cinematic_load(runtime, simulation, loser, 9);
    KiCombatHooks hooks = {.sound = sound, .sound_context = context};
    unsigned character = simulation->fighters[loser].character;
    if (!runtime->announcer.ultra_mode) {
        emit_sound(runtime, &hooks, simulation->tick, character, loser, 5389, true, 0x88006f8c);
        runtime->announcer.suppression = 80;
    }
    emit_sound(runtime, &hooks, simulation->tick, character, loser, 3, true, 0x88006fa4);
    /* 06FB4 and 06FBC publish only after the sound calls return. */
    finish->result_owner = loser + 8;
    finish->result_ticks = 240;
    cinematic_load(runtime, simulation, other, other_index);
    return true;
}

static void cinematic_advance(KiCombatRuntime *runtime, const KiSimulation *simulation,
                              unsigned player) {
    KiCinematicState *cinematic = &runtime->finishing.cinematic[player];
    if (!cinematic->remaining) {
        return;
    }
    unsigned sectors =
        cinematic->rate < cinematic->remaining ? cinematic->rate : cinematic->remaining;
    cinematic->remaining -= sectors;
    cinematic->sector += sectors;
    if (cinematic->first) {
        unsigned character = simulation->fighters[player].character;
        const KiCinematic *definition = &ki_cinematics[character][cinematic->index];
        runtime->finishing.groups[character][definition->group] = cinematic->index + 1;
        cinematic->first = 0;
    }
}

/* 0d064 runs after perspective projection, including actor-freeze frames. */
static void finishing_scene_tick(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                 KiSimulation *simulation) {
    KiFinishingScene *scene = &runtime->finishing.scene;
    if (!scene->phase) {
        return;
    }
    if (scene->phase != 250) {
        ++scene->phase;
    }
    unsigned player = scene->player;
    if (hooks && hooks->order) {
        hooks->order(hooks->context, player, 1);
    }
    int age = scene->phase - 4;
    if (age <= 0) {
        return;
    }
    KiFighter *fighter = &simulation->fighters[player];
    KiCombatState *state = &runtime->players[player];
    state->group = 180;
    state->frame = age >= 40 ? 11 : ((simulation->tick + 221) & 4) ? 4 : 1;
    fighter->sprite_scale_x = fighter->sprite_scale_y = 2560;
    if (age >= 40) {
        if (age == 40) {
            ki_simulation_shake(simulation, 4);
            runtime->finishing.flash = 31;
            fighter->shadow_hidden = true;
        }
        scene->step = -8;
        if (age < 71) {
            scene->dx = scene->dy = scene->dz = 0;
        }
    }
    scene->x += scene->dx;
    scene->y += scene->dy;
    scene->dz -= 32768;
    scene->z += scene->dz;
    fighter->shadow_height_q8 = scene->z >> 8;
    /* At age40 the word write to84e8 also clears its byte84eb offset. */
    int32_t shake = age == 40 ? 0 : (simulation->camera_y_q8 - 218112) * 256;
    fighter->screen_x = scene->x / 65536.0f;
    fighter->screen_y = (scene->y - scene->z - shake) / 65536.0f;
    fighter->screen_x_q16 = scene->x;
    fighter->screen_y_q16 = scene->y - scene->z - shake;
    scene->step += 8;
    scene->base += scene->step;
    fighter->projection_scale = scene->base;
    fighter->action_visual = state->active != 0;
    fighter->action_group = state->group;
    fighter->action_frame = state->frame;
}

void ki_combat_announcer_tick(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                              const KiSimulation *simulation, bool match_clock_nonzero) {
    KiFinishingState *finishing = &runtime->finishing;
    /* 0180c–01838 stores the danger pulse mask even when no finisher tint is
     * active. It comes from drawing code but is game state, so the tick
     * sets it. */
    if (!finishing->tint && !finishing->tint_target && runtime->announcer.danger_dialog) {
        finishing->tint_mask = 0x7fe0;
    }
    /* Main-loop hold/result clocks and C03c tint run even during hit freeze. */
    if (finishing->hold) {
        --finishing->hold;
    }
    if (finishing->hold2) {
        --finishing->hold2;
    }
    finishing->flash_draw = finishing->flash; /* Draw015ec precedes C020's timer decrement. */
    if (finishing->flash) {
        --finishing->flash;
    }
    if (finishing->result_owner) {
        if (finishing->type && finishing->delay) {
            --finishing->delay;
            finishing->result_ticks = 195;
            /* 022fc–02370, then02f74: score from the first scored contact's FC
             * low24, not from FF's press/release selection byte. */
            unsigned player = (finishing->result_owner & 1) ^ 1;
            KiActorCommands *commands = &runtime->commands[player];
            if (!finishing->delay && commands->hits >= 3) {
                KiVitalState *vitals = &runtime->vitals[player];
                vitals->score += 100000 + 4 * (vitals->score - commands->combo_score_base);
                queue_combo_result(runtime, player, commands->hits + 100);
            }
        }
        /* 02378/02380/02384: load byte, subtract, then store its low byte.
         * Mode nonzero also reaches old0 -> FF; branches use the untruncated
         * result. The preceding C3 refresh is decremented in this same call. */
        int result_ticks = (int)finishing->result_ticks - 1;
        finishing->result_ticks = (uint8_t)result_ticks;
        /* 0239c–0240c: current human winner, first bar and untouched life.
         * The HUD draws the perfect text separately. */
        unsigned player = (finishing->result_owner & 1) ^ 1;
        if (result_ticks == 100 && runtime->result_mode == KI_RESULT_ORDINARY &&
            match_clock_nonzero && !(runtime->cpu_mask & (1u << player)) &&
            !runtime->vitals[player].second_bar && runtime->vitals[player].life_q8 == 0x7800) {
            runtime->vitals[player].score += 100000;
            emit_sound(runtime, hooks, simulation->tick, simulation->fighters[player].character,
                       player, 1517, true, 0x88002400);
            emit_sound(runtime, hooks, simulation->tick, simulation->fighters[player].character,
                       player, 3517, true, 0x88002408);
        }
    }
    if (finishing->tint != finishing->tint_target && (finishing->tint || finishing->tint_target)) {
        unsigned n = finishing->tint + 1 + (finishing->tint_target >= 80 ? 3 : 0);
        finishing->tint = n > finishing->tint_target ? finishing->tint - 1u : n;
    }
    /* 8800beb8, ordinary entries3..12 and breaker99. Higher ordinary counts
     * clamp to12; breaker repeats every8 ticks through timer112. Danger-dialog
     * 8524 and ultimate result writers remain separate open match paths. */
    static const uint16_t commands[] = {5334, 5337, 5338, 5344, 5340, 5350, 5348, 5341, 5346, 5352};
    for (unsigned player = 0; player < 2; ++player) {
        if (!runtime->announcer.timer[player]) {
            continue;
        }
        unsigned timer = --runtime->announcer.timer[player],
                 count = runtime->announcer.count[player];
        if (count >= 100) { /* B714–B724 bypasses ordinary danger/suppression. */
            if (timer == 88) {
                emit_sound(runtime, hooks, simulation->tick, simulation->fighters[player].character,
                           player, 5524, true, 0x8800b760);
            }
            continue;
        }
        bool breaker = count == 99;
        if (count < 3 || count > 99 || (breaker ? (timer < 112 || (timer & 7)) : timer != 136)) {
            continue;
        }
        if (runtime->announcer.danger_dialog) {
            continue; /* B740. */
        }
        runtime->announcer.suppression = 130;
        if (hooks && hooks->sound) {
            /* B760 enters03e24, bypassing the suppression it just established. */
            KiSoundEvent event = {simulation->tick,
                                  0x8800b760,
                                  (breaker ? 5358
                                   : count >= 13 && runtime->announcer.ultra_mode
                                       ? 5354
                                       : commands[count < 13 ? count - 3 : 9]),
                                  simulation->fighters[player].character,
                                  player,
                                  1,
                                  0};
            hooks->sound(hooks->sound_context, &event);
        }
    }
    /* Main-loop01500 runs after HUD, even during hit-freeze. */
    if (runtime->announcer.danger_dialog) {
        --runtime->announcer.danger_dialog; /* D040. */
    }
    if (runtime->announcer.suppression) {
        --runtime->announcer.suppression;
    }
}

void ki_combat_stage_fall_tick(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                               KiSimulation *simulation) {
    if (!simulation->stage_fall_ticks) {
        return;
    }
    unsigned player = simulation->stage_fall_player;
    KiFighter *fighter = &simulation->fighters[player];
    KiCombatState *state = &runtime->players[player];
    const KiProjectedFallParameters *parameters = ki_projected_fall_parameters(simulation->stage);
    assert(parameters);
    fighter->shadow_hidden = fighter->elevation_q8 < 0;
    /* 01e78 clears the reaction flags before 01f64 skips the replacement pose for Eyedol. */
    if (!simulation->stage_fall_scene.disabled && fighter->elevation_q8 < 0 &&
        !runtime->finishing.cinematic[player].remaining) {
        state->flags &= ~0x30u;
        runtime->finishing.display = 2;
        if (fighter->character != KI_CHARACTER_EYEDOL) {
            state->timer_q8 = 8192;
            state->group = 180;
            state->frame = ((simulation->tick + 221) & 4) ? 4 : 1;
            state->glow = fighter->character == KI_CHARACTER_CINDER ? 180 : 0;
            fighter->sprite_scale_x = fighter->sprite_scale_y = 2560;
        }
    }
    if (simulation->stage_fall_scene.disabled) {
        unsigned cue =
            ki_projected_fall_scene_tick(&simulation->stage_fall_scene, parameters,
                                         ki_projected_fall_overlay_frames(simulation->stage));
        if (cue) {
            emit_sound(runtime, hooks, simulation->tick, fighter->character, player, cue, true,
                       0x88014738);
        }
        if (simulation->stage_fall_scene.draw_body) {
            state->flags &= ~0x30u;
            fighter->screen_x_q16 = 160 * 65536;
            fighter->screen_y_q16 = simulation->stage_fall_scene.draw_y * 65536;
            fighter->screen_x = 160;
            fighter->screen_y = simulation->stage_fall_scene.draw_y;
            fighter->projection_scale = 4096;
            fighter->sprite_scale_x = fighter->sprite_scale_y = 1792;
            ++simulation->stage_fall_draw_ticks;
            /* 01ed8 ->06f5c, not ordinary defeat opcode22. Sky9 can end a match
             * while the victim still has positive life on its first bar. */
            if (simulation->stage_fall_draw_ticks == 48 && !runtime->finishing.result_owner) {
                if (!runtime->announcer.ultra_mode) {
                    emit_sound(runtime, hooks, simulation->tick, fighter->character, player, 5384,
                               true, 0x88006f8c);
                    runtime->announcer.suppression = 80;
                }
                emit_sound(runtime, hooks, simulation->tick, fighter->character, player, 3, true,
                           0x88006fa4); /* Existing native result music policy. */
                runtime->finishing.result_owner = player + 8;
                runtime->finishing.result_ticks = 240;
                runtime->vitals[player].defeated = 1;
                if (!cinematic_load(runtime, simulation, 1 - player, 0)) {
                    state->error = 0x88006fb8;
                }
            }
        }
    }
    /* 01f04 selects this actor's current body, including ordinary idle after
     * the Sky Platform reaction returns with life left. Do not keep the pose
     * of a script that has finished. */
    fighter->action_visual = state->active != 0;
    fighter->action_group = state->group;
    fighter->action_frame = state->frame;
    fighter->action_glow = state->glow;
    fighter->action_timer_q8 = state->timer_q8;
}
