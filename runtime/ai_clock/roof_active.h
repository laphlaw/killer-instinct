#pragma once
#include "roof_camera.h"
#include "roof_fighters.h"
#include "roof_objects.h"
#include "roof_overlay.h"
#include "roof_sky.h"

typedef struct {
    unsigned camera, setup, sky, overlay, objects[2], projection, aux, scene, world, fighters;
    unsigned display, hud;
} KiRoofActiveWork;

/* 12B8 through 1374, excluding interrupt service. The order array in
 * state must carry forward from the last display, including READY. */
static inline bool roof_display_work(KiRoofActiveWork w, KiRoofActiveWork *out,
                                     const KiGame *before, const KiGame *after, unsigned pass,
                                     bool twice, const KiCastleBanks *banks,
                                     const KiProjectedDrawAsset *mesh,
                                     KiProjectedDrawState *state) {

    const KiSimulation *s = &after->simulation;
    unsigned stage = s->stage;
    w.setup = roof_setup_cycles(&s->projected_motion, w.camera, twice);
    w.sky = roof_sky_cycles(after);
    w.overlay = roof_overlay(mesh->source, after);
    w.projection = roof_projection(after);
    w.aux = roof_aux_cycles(stage, pass, twice);
    KiProjectedWorld6 a6 = before->projected_scene6.objects;
    KiProjectedWorld8 a8 = before->projected_scene8.objects;
    for (unsigned i = 0; i <= twice; i++) {
        w.objects[i] = 5 * i + (stage == 6   ? roof_castle_objects(&a6, after)
                                : stage == 8 ? roof_desert_objects(&a8, after)
                                             : 14);
    }
    if (!w.overlay || !roof_scene_work(after, mesh, state, &w.scene, &w.world)) {
        return false;
    }
    w.display = 2 + w.setup + w.sky + w.overlay + w.projection + w.aux + w.objects[0] +
                w.objects[1] + w.scene + w.world + w.fighters + 14;
    KiClockWork work = {0};
    KiCastleDisplay d = {.banks = banks, .work = &work};
    unsigned t = before->simulation.tick;
    castle_hud_pass(&d, after, t, before->combat.round_ticks, before->combat.announcer.timer[1],
                    before->match_clock);
    if (d.failed || work.hud < 14526) {
        return false;
    }
    /* The join prompt advances once per display, the announcer and
     * life bars once per simulation update. */
    unsigned labels = stage == 6 ? 13726 : stage == 7 ? 14040 : 13885;
    w.hud = work.hud - 14526 + labels + 27 +
            3430 * ((((17 + pass) & 31) >= 13) - (((18 + t) & 31) >= 13)) +
            3 * (before->combat.announcer.suppression || after->combat.announcer.suppression);
    *out = w;
    return true;
}

static inline bool roof_active_work(KiRoofActiveWork *out, const KiGame *before,
                                    const KiGame *after, unsigned pass, bool twice, unsigned clock,
                                    const KiCastleBanks *banks, const KiProjectedDrawAsset *mesh,
                                    KiProjectedDrawState *state) {
    KiRoofActiveWork w = {0};
    unsigned stage = after->simulation.stage;
    unsigned shake = castle_shake_work(after, before->simulation.shake_active, clock);
    unsigned front = roof_front_slot(before);
    if (front == 32 || !mesh || !mesh->source || mesh->source->original_stage != stage ||
        !roof_active_camera(&before->simulation.projected_motion, after, pass, twice, shake,
                            &w.camera) ||
        !roof_active_fighters(after, banks, before->effects.order[front], &w.fighters)) {
        return false;
    }
    return roof_display_work(w, out, before, after, pass, twice, banks, mesh, state);
}

/* 13E8 through 1408, without another display. */
static inline unsigned roof_extra_tail(const KiGame *before, const KiGame *after, unsigned clock) {
    return 158 + 219 * !!before->combat.round_ticks +
           castle_shake_work(after, before->simulation.shake_active, clock);
}
