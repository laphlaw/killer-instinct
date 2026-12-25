/* Handles the additional opponent and arena state in desktop Endurance bouts. */
#include "endurance.h"
#include "core/stages.h"
#include <string.h>

void ki_endurance_reset(KiEndurance *state) {
    uint32_t rng = state->rng;
    *state = (KiEndurance){.rng = rng};
}

bool ki_endurance_first_opponent(const KiEndurance *state, const KiSession *session,
                                 const KiGame *game, bool enhanced) {
    unsigned opponent = session->characters[1];
    bool home_stage =
        (opponent == KI_CHARACTER_SPINAL && session->arena == KI1_STAGE_CASTLE_ROOFTOP) ||
        (opponent == KI_CHARACTER_FULGORE && session->arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE);
    return !state->active && enhanced && session->phase == KI_SESSION_FIGHT &&
           session->mode == KI_SESSION_ARCADE && home_stage &&
           game->simulation.stage == session->arena;
}

bool ki_endurance_music_low(const KiGame *game) {
    for (unsigned p = 0; p < 2; ++p) {
        if (game->combat.vitals[p].second_bar && game->combat.vitals[p].life_q8 <= 0x2000) {
            return true;
        }
    }
    return false;
}

bool ki_endurance_suppress_sound(const KiEndurance *state, const KiSession *session,
                                 const KiGame *game, bool enhanced, const KiSoundEvent *event) {
    unsigned human_side = ki_session_fight_side(session, 0), cpu_side = human_side ^ 1;
    if (!ki_endurance_first_opponent(state, session, game, enhanced) ||
        game->combat.vitals[cpu_side].life_q8 || !game->combat.vitals[cpu_side].second_bar ||
        game->combat.vitals[human_side].defeated ||
        (!game->combat.vitals[human_side].life_q8 && game->combat.vitals[human_side].second_bar) ||
        !event->direct) {
        return false;
    }
    return event->source == 0x880031cc || event->source == 0x88006fa4 ||
           event->source == 0x8800abd0 || event->source == 0x88006f8c || !event->value;
}

/* Enter just beyond the current screen edge, within the arena's physical
 * bounds. Projecting along X keeps the entrance aligned with this camera. */
static int32_t entrance_x(const KiSimulation *simulation, const KiFighter *prior, int side) {
    int32_t edge[3], unit[3];
    ki_simulation_project_point(simulation, prior->x_q8, prior->ground_q8, 68608 + prior->depth_q8,
                                edge);
    ki_simulation_project_point(simulation, prior->x_q8 + 256, prior->ground_q8,
                                68608 + prior->depth_q8, unit);
    int32_t slope = unit[0] - edge[0];
    int32_t target = (side > 0 ? 350 : -30) * 65536;
    int64_t spawn = prior->x_q8;
    if (slope) {
        spawn += (int64_t)(target - edge[0]) * 256 / slope;
    }
    if (spawn < -140000) {
        spawn = -140000;
    }
    if (spawn > 140000) {
        spawn = 140000;
    }
    return (int32_t)spawn;
}

bool ki_endurance_step(KiEndurance *state, KiSession *session, KiGame *game, bool enhanced) {
    unsigned human_side = ki_session_fight_side(session, 0), cpu_side = human_side ^ 1;
    if (!ki_endurance_first_opponent(state, session, game, enhanced) ||
        game->combat.vitals[cpu_side].life_q8 || !game->combat.vitals[cpu_side].second_bar ||
        game->combat.vitals[human_side].defeated ||
        (!game->combat.vitals[human_side].life_q8 && game->combat.vitals[human_side].second_bar)) {
        return false;
    }
    unsigned defeated = session->characters[1];

    /* Keep Endurance randomness independent of the ladder and arcade CPU. */
    if (!state->rng) {
        state->rng = session->rng ^ session->ticks ^ 0x454e4455u;
    }
    state->rng = state->rng * 1664525u + 1013904223u;
    static const unsigned roster[] = {
        KI_CHARACTER_COMBO,   KI_CHARACTER_SABREWULF, KI_CHARACTER_JAGO,   KI_CHARACTER_ORCHID,
        KI_CHARACTER_THUNDER, KI_CHARACTER_GLACIUS,   KI_CHARACTER_CINDER, KI_CHARACTER_RIPTOR};
    unsigned character = roster[(state->rng >> 16) % 8];
    KiFighter dead = game->simulation.fighters[cpu_side];
    /* Use the ordinary KO resting frame. The standing Danger actor can recover. */
    unsigned corpse_group = defeated == KI_CHARACTER_SPINAL ? 90 : 80;
    state->corpse = (KiEffect){.type = 19,
                               .owner = cpu_side,
                               .character = defeated,
                               .x = dead.x_q8,
                               .y = dead.ground_q8,
                               .z = 68608 + dead.depth_q8,
                               .group = corpse_group,
                               .frame = defeated == KI_CHARACTER_SPINAL ? 10 : 14,
                               .facing = dead.facing,
                               .palette = ((game->combat.commands[cpu_side].morph_character
                                                ? game->combat.commands[cpu_side].morph_palette
                                                : game->combat.commands[cpu_side].body_palette) &
                                           127) +
                                          1};

    /* Clear the completed bout's winner pose, result locks, projectiles and
     * combo bookkeeping. Retain world/camera/stage clocks and the exact human
     * health, bar, score and HUD display. No full stage/match reset occurs. */
    KiGame fresh;
    unsigned fighters[2];
    fighters[human_side] = session->characters[0];
    fighters[cpu_side] = character;
    ki_game_reset_players(&fresh, fighters[0], fighters[1], 1u << cpu_side);
    KiVitalState human = game->combat.vitals[human_side];
    uint8_t human_palette = game->combat.commands[human_side].morph_character
                                ? game->combat.commands[human_side].morph_palette
                                : game->combat.commands[human_side].body_palette;
    KiFighter prior = game->simulation.fighters[human_side];
    game->combat = fresh.combat;
    game->combat.vitals[human_side] = human;
    game->combat.commands[human_side].body_palette = human_palette;
    game->effects = fresh.effects;
    memcpy(game->animation, fresh.animation, sizeof game->animation);
    memset(game->previous_held, 0, sizeof game->previous_held);
    game->hud.players[cpu_side] = fresh.hud.players[cpu_side];
    game->simulation.fighters[human_side] = fresh.simulation.fighters[human_side];
    KiFighter *player = &game->simulation.fighters[human_side];
    player->x_q8 = prior.x_q8;
    player->depth_q8 = prior.depth_q8;
    player->ground_q8 = prior.ground_q8;
    player->elevation_q8 = prior.ground_q8;
    player->facing = prior.facing;

    /* Boot an ordinary directional jump, using the production locomotion
     * initializer/character animation rather than an invented jump pose. */
    int side = prior.screen_x < 160 ? 1 : -1;
    KiInput entrance[2] = {0};
    entrance[cpu_side] = (KiInput){.direction = -side, .up = true, .pressed_up = true};
    fresh.simulation.fighters[cpu_side].facing = -side;
    ki_simulation_tick_inputs(&fresh.simulation, entrance);
    game->simulation.fighters[cpu_side] = fresh.simulation.fighters[cpu_side];
    KiFighter *incoming = &game->simulation.fighters[cpu_side];
    incoming->x_q8 = entrance_x(&game->simulation, &prior, side);
    /* Enhanced entrance covers the distance in one leap; ordinary character
     * gravity, poses and subsequent CPU controls take over immediately. */
    incoming->velocity_x_q8 *= 3;
    incoming->depth_q8 = prior.depth_q8;
    incoming->ground_q8 = prior.ground_q8;
    incoming->elevation_q8 += prior.ground_q8;
    incoming->facing = -side;
    ki_animation_tick(&game->animation[cpu_side], cpu_side, incoming);
    game->simulation.prior_fighters[human_side] = *player;
    game->simulation.prior_fighters[cpu_side] = *incoming;
    game->simulation.freeze_actors = false;
    game->simulation.stage_zoom_hold = game->simulation.stage_zoom_ticks = 0;
    ki_simulation_axis(&game->simulation);
    ki_simulation_project(&game->simulation);
    session->characters[1] = character;
    state->active = true;
    return true;
}

KiEffect ki_endurance_corpse(const KiEndurance *state, const KiGame *game) {
    KiEffect corpse = state->corpse;
    int32_t point[3];
    ki_simulation_project_point(&game->simulation, corpse.x, corpse.y, corpse.z, point);
    corpse.sx = point[0];
    corpse.sy = point[1];
    corpse.scale = game->simulation.stage == KI1_STAGE_INDUSTRIAL_WAREHOUSE ? 4096 : point[2] >> 9;
    return corpse;
}
