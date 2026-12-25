/* Native Canyon host wiring/lifetime/pure-composition checks. No source state
 * injection and no claim of cross-mode original sky-lifetime equivalence. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include "platform/desktop/game/stage.h"
#include "ki_platform.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void arrays_same(const KiLayeredScene *a, const KiLayeredScene *b) {
    assert(!memcmp(a->objects, b->objects, sizeof a->objects));
    assert(!memcmp(a->clouds, b->clouds, sizeof a->clouds));
    assert(!memcmp(a->draw_objects, b->draw_objects, sizeof a->draw_objects));
    assert(!memcmp(a->draw_clouds, b->draw_clouds, sizeof a->draw_clouds));
}

int main(int argc, char **argv) {
    assert(argc == 2);
    ki_asset_root(argv[1]);
    unsigned canyon = ki_stage_index("canyon");
    assert(canyon == 12 && ki_stage_count() == 17);
    ki_stage_select(canyon);
    KiGame g = {0};
    int n;
    uint8_t *bank = ki_asset_load("/hit-effects.bin", &n);
    assert(n == KI_FX_BYTES);
    ki_stage_reset(&g, 0, 2, 0, bank);
    assert(g.simulation.stage == KI1_STAGE_CANYON && g.canyon_scene.initialized &&
           g.layered_scene.initialized);
    assert(g.layered_scene.sky_count == 100 && g.layered_scene.sky_cadence == 2);
    const uint8_t music[] = {36, 37, 37, 38};
    assert(!memcmp(ki_stage_music(), music, 4));
    KiLayeredScene boot = g.layered_scene;
    for (unsigned i = 0; i < 300; ++i) {
        KiTickInput in = {.tick = i};
        assert(ki_game_step(&g, bank, &in));
    }
    assert(g.layered_scene.view.sky_frame == 50 && g.layered_scene.view.sky_phase == 0);
    assert(!memcmp(boot.clouds, g.layered_scene.clouds, sizeof boot.clouds));
    assert(!memcmp(boot.draw_clouds, g.layered_scene.draw_clouds, sizeof boot.draw_clouds));
    assert(memcmp(boot.objects, g.layered_scene.objects, sizeof boot.objects));
    KiGame expected = g;
    assert(ki_game_canyon_scene_init(&expected, bank, KI_FX_BYTES));
    KiLayeredScene prior = g.layered_scene;
    ki_stage_reset(&g, 0, 2, 2, bank);
    assert(!memcmp(&g.canyon_scene, &expected.canyon_scene, sizeof g.canyon_scene));
    arrays_same(&prior, &g.layered_scene);
    assert(g.layered_scene.view.sky_frame == prior.view.sky_frame &&
           g.layered_scene.view.sky_phase == prior.view.sky_phase);
    unsigned bats = 0;
    for (unsigned i = 2; i < 32; ++i) {
        if (g.effects.actors[i].type == 18 && g.effects.actors[i].owner == 1 &&
            g.effects.actors[i].kind == 20) {
            ++bats;
        }
    }
    assert(bats == 3 && g.combat.commands[1].orbit_count == 3);
    KiCanyonScene geometry = g.canyon_scene;
    ki_stage_select(0);
    ki_stage_reset(&g, 0, 2, 0, bank);
    assert(g.simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE &&
           !memcmp(&geometry, &g.canyon_scene, sizeof geometry));
    arrays_same(&prior, &g.layered_scene);
    /* Force the documented stage-switch guard into both cadence/count domains. */
    g.layered_scene.view.sky_frame = 99;
    g.layered_scene.view.sky_phase = 1;
    ki_stage_select(11);
    ki_stage_reset(&g, 0, 2, 0, bank);
    assert(g.layered_scene.sky_count == 40 && g.layered_scene.sky_cadence == 4);
    assert(g.layered_scene.view.sky_frame == 19 && g.layered_scene.view.sky_phase == 1);
    assert(!memcmp(&geometry, &g.canyon_scene, sizeof geometry));
    arrays_same(&prior, &g.layered_scene);
    g.layered_scene.view.sky_phase = 3;
    ki_stage_select(canyon);
    ki_stage_reset(&g, 0, 2, 0, bank);
    assert(g.layered_scene.view.sky_frame == 19 && g.layered_scene.view.sky_phase == 1);
    assert(g.layered_scene.sky_count == 100 && g.layered_scene.sky_cadence == 2);
    arrays_same(&prior, &g.layered_scene);
    uint32_t hash = ki_game_hash(&g);
    uint16_t pixels[76800], again[76800];
    memset(pixels, 0xff, sizeof pixels);
    memset(again, 0, sizeof again);
    ki_stage_back(pixels, &g);
    ki_stage_front(pixels, &g);
    ki_stage_back(again, &g);
    ki_stage_front(again, &g);
    assert(hash == ki_game_hash(&g) && !memcmp(pixels, again, sizeof pixels));
    uint8_t saved[KI_GAME_STATE_CAPACITY];
    size_t size = ki_game_save(&g, saved, sizeof saved);
    KiGame restored;
    assert(size && ki_game_load(&restored, saved, size));
    ki_stage_select(0);
    assert(ki_stage_restore(&restored) && ki_stage_is_canyon());
    assert(hash == ki_game_hash(&restored));
    for (unsigned test = 0; test < 3; ++test) {
        KiGame bad = g;
        if (test == 0) {
            bad.layered_scene.sky_count = 0;
        }
        if (test == 1) {
            bad.layered_scene.view.sky_frame = bad.layered_scene.sky_count;
        }
        if (test == 2) {
            bad.canyon_scene.geometry.actor[0].value[KI_CG_POINT] = 2;
        }
        size = ki_game_save(&bad, saved, sizeof saved);
        assert(size && !ki_game_load(&restored, saved, size) && ki_game_hash(&restored) == hash);
    }
    KiGame incompatible = g;
    incompatible.layered_scene.sky_count = 60;
    assert(!ki_stage_restore(&incompatible));
    printf("CANYON_HOST persistent_geometry=pass sky_objects=pass inactive_clouds=pass "
           "mode_switch_guard=pass owned_bats=3 pure_composition=pass canonical_restore=pass "
           "malformed_scene=3 incompatible_asset=pass state_bytes=%zu\n",
           size);
    free(bank);
    return 0;
}
