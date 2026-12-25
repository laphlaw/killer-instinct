#pragma once
#include "core/stages.h"

/* Scenes place two fighters, replay pad words, and watch for named events. */
typedef struct {
    uint16_t fall, drop, ultra, finisher, lightning, blood, blood_sum, actors, result, danger;
    uint16_t projectile_clash;
} ExploreSceneEvents;

typedef struct {
    uint16_t combo_hits, first_hit, last_hit, other_hits, projectile_ticks;
} ExploreSceneMelee;

static ExploreSceneEvents explore_scene_events;
static ExploreSceneMelee explore_scene_melee;

static const ExploreScene *explore_scene(void) {
    return &explore_scenes[explore_case_index];
}

static void explore_scene_load_report(KiN64ArenaRenderer *stage, bool *stage_loaded) {
    const unsigned count = sizeof explore_load_stages / sizeof *explore_load_stages;
    for (unsigned i = 0; i < count; ++i) {
        if (*stage_loaded) {
            ki_n64_arena_close(stage);
        }
        const uint64_t start = get_ticks();
        load_reserved_stage(stage, explore_load_stages[i]);
        *stage_loaded = true;
        debugf("EXPLORE_LOAD stage=%u us=%u\n", explore_load_stages[i],
               (unsigned)TIMER_MICROS(get_ticks() - start));
    }
}

/* Pad words are stored as runs: ticks, player one, player two. */
static unsigned explore_scene_input(unsigned tick, unsigned player) {
    const ExploreScene *scene = explore_scene();
    for (unsigned i = 0; i < scene->pad_count; ++i) {
        const uint16_t *run = explore_pads[scene->pad_first + i];
        if (tick < run[0]) {
            return run[1 + player];
        }
        tick -= run[0];
    }
    return 0;
}

static void explore_scene_place(void) {
    const ExploreScene *scene = explore_scene();
    KiFighter *fighters = game.simulation.fighters;
    explore_scene_events = (ExploreSceneEvents){0};
    if (EXPLORE_MELEE_SCENE) {
        explore_scene_melee = (ExploreSceneMelee){0};
    }
    if (scene->distance_q8) {
        /* Player one faces right. An edge value puts the rival next to the roof edge. */
        const int rival =
            scene->edge_q8 ? (int)scene->edge_q8 : 264 * 256 + (int)scene->distance_q8 / 2;
        fighters[1].x_q8 = rival;
        fighters[0].x_q8 = rival - (int)scene->distance_q8;
        fighters[0].facing = 1;
        fighters[1].facing = -1;
        game.simulation.separation_distance_q8 = scene->distance_q8;
        if (scene->edge_q8) {
            game.simulation.target_x_q8 = game.simulation.camera_x_q8 =
                rival - (int)scene->distance_q8 / 2;
        }
        ki_simulation_project(&game.simulation);
    }
    KiVitalState *life = &game.combat.vitals[1];
    if (scene->life_q8 || scene->danger || scene->depleted) {
        life->life_q8 = scene->depleted ? 0 : scene->life_q8 ? scene->life_q8 : 0x1000;
        life->second_bar = 1;
        if (scene->depleted) {
            fighters[1].zero_life = true;
        } else if (scene->danger) {
            life->danger = 1;
            life->danger_ticks = 100;
            game.combat.commands[1].finish = 1;
        }
        game.hud.players[1].life_q8 = game.hud.players[1].display_q8 = life->life_q8;
        game.hud.players[1].second_bar = 1;
    }
}

static void explore_scene_watch(void) {
    ExploreSceneEvents *e = &explore_scene_events;
    const KiCombatRuntime *combat = &game.combat;
    unsigned blood = 0;
    bool projectile = false;
    for (unsigned i = 2; i < sizeof game.effects.actors / sizeof game.effects.actors[0]; ++i) {
        blood += game.effects.actors[i].frame && game.effects.actors[i].type == 17;
        if (EXPLORE_MELEE_SCENE) {
            projectile |= game.effects.actors[i].frame && game.effects.actors[i].type == 18;
        }
    }
    if (EXPLORE_MELEE_SCENE) {
        ExploreSceneMelee *melee = &explore_scene_melee;
        melee->projectile_ticks += projectile;
        if (combat->hit_event.serial != explore_hits) {
            const unsigned slot = combat->last_attack_slot;
            const KiFighter *fighters = game.simulation.fighters;
            /* The last attack slot points to either a fighter or an effect actor. */
            if (combat->hit_event.serial == explore_hits + 1 && slot &&
                combat->attacks[slot - 1].owner == 0 && !fighters[0].airborne &&
                !fighters[1].airborne) {
                if (!melee->first_hit) {
                    melee->first_hit = game.simulation.tick;
                }
                melee->last_hit = game.simulation.tick;
                if (combat->commands[0].hits > melee->combo_hits) {
                    melee->combo_hits = combat->commands[0].hits;
                }
            } else {
                ++melee->other_hits;
            }
        }
    }
    e->fall += game.simulation.stage_fall_ticks != 0;
    e->drop += combat->finishing.scene.phase != 0;
    e->ultra += combat->announcer.ultra_mode != 0;
    e->finisher += combat->finishing.type != 0;
    e->lightning += arena == KI1_STAGE_CASTLE_ROOFTOP && game.projected_flash.draw_level != 0;
    e->result += combat->finishing.result_owner != 0;
    e->danger += combat->announcer.danger_dialog != 0;
    e->blood_sum += blood;
    if (blood > e->blood) {
        e->blood = blood;
    }
    if (game.effects.active > e->actors) {
        e->actors = game.effects.active;
    }
}

static void explore_scene_sound(const KiSoundEvent *event) {
    /* on_projectile_clash emits this source once per actual projectile overlap. */
    if (event->source == 0x8800aaa8u) {
        ++explore_scene_events.projectile_clash;
    }
}

static void explore_scene_print(void) {
    const ExploreSceneEvents *e = &explore_scene_events;
    debugf("EXPLORE_SCENE case=%u fall=%u drop=%u ultra=%u finisher=%u lightning=%u blood=%u "
           "blood_sum=%u actors=%u result=%u danger=%u projectile_clash=%u\n",
           explore_case_index, e->fall, e->drop, e->ultra, e->finisher, e->lightning, e->blood,
           e->blood_sum, e->actors, e->result, e->danger, e->projectile_clash);
    if (EXPLORE_MELEE_SCENE) {
        const ExploreSceneMelee *melee = &explore_scene_melee;
        debugf("EXPLORE_MELEE case=%u combo_hits=%u first_hit=%u last_hit=%u other_hits=%u "
               "projectile_ticks=%u\n",
               explore_case_index, melee->combo_hits, melee->first_hit, melee->last_hit,
               melee->other_hits, melee->projectile_ticks);
    }
}
