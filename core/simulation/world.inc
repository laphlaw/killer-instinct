/* Stage worlds: axes and distance, ground, world clipping, camera setup and
 * resets for each stage. Private implementation included by simulation.c. */

#include <fenv.h>
#include <float.h>
#include <math.h>
#include "core/simulation/flat_effect_projection.h"
#include "core/simulation/layered_effect_projection.h"

void ki_simulation_sky_platform_world_point(int32_t x, int32_t y, int32_t z, float out[3]) {
    ki_layered_effect_world_point(KI1_STAGE_SKY_PLATFORM, x, y, z, out);
}

void ki_simulation_project_point(const KiSimulation *simulation, int32_t ax, int32_t ay, int32_t az,
                                 int32_t out[3]) {
    if (ki_effect_uses_actor_camera(simulation->stage)) {
        float v[1][3];
        ki_layered_effect_world_point(simulation->stage, ax, ay, az, v[0]);
        ki_layered_project_count(&simulation->projected_actor_camera, v, (int32_t (*)[3])out, 1);
        return;
    }
    if (ki_effect_uses_stage_camera(simulation->stage)) {
        float v[1][3];
        ki_layered_effect_world_point(simulation->stage, ax, ay, az, v[0]);
        project_layered_simulation(simulation, v, (int32_t (*)[3])out, 1);
        return;
    }
    const KiFlatEffectCamera camera =
        ki_flat_effect_camera(simulation->camera_x_q8, simulation->camera_y_q8);
    float screen[3];
    if (!ki_flat_effect_project(&camera, ax, ay, az, screen)) {
        out[2] = 0;
        return;
    }
    for (unsigned i = 0; i < 3; ++i) {
        out[i] = (int32_t)lrintf(screen[i]);
    }
}

static int projected(const KiSimulation *simulation) {
    return ki_simulation_world_axes(simulation);
}

static bool arcade_flat_axis(const KiSimulation *simulation) {
    const KiPlanarWorld *world = &simulation->planar_world;
    return !projected(simulation) && !world->radius_q8 && !world->pair_limit_q8 &&
           !world->unlimited_separation;
}

void ki_simulation_axis(KiSimulation *simulation) {
    int32_t x = simulation->fighters[1].x_q8 - simulation->fighters[0].x_q8;
    if (!projected(simulation)) {
        if (abs(x) >= 3000) {
            simulation->axis_x = x < 0 ? -256 : 256;
            simulation->separation_distance_q8 = abs(x);
        }
        return;
    }
    int32_t z = simulation->fighters[1].depth_q8 - simulation->fighters[0].depth_q8;
    float dx = (float)x, dz = (float)z, square = dx * dx + dz * dz, distance = sqrtf(square);
    if (distance >= 3000.0f) {
        float inverse = 1.0f / distance;
        simulation->separation_distance_q8 = (int32_t)lrintf(distance);
        simulation->axis_x = (int32_t)lrintf((inverse * dx) * 256.0f);
        simulation->axis_z = (int32_t)lrintf((inverse * dz) * 256.0f);
    }
}

bool ki_flat_axis_measure(KiFlatAxis *result, int32_t x0_q8, int32_t z0_q8, int32_t x1_q8,
                          int32_t z1_q8) {
/* This function sets the rounding mode and must not fuse a multiply and an
 * add. GCC ignores these pragmas, so every GCC build passes -frounding-math
 * and -ffp-contract=off instead. */
#ifdef __clang__
#pragma STDC FENV_ACCESS ON
#pragma STDC FP_CONTRACT OFF
#endif
    if (!result) {
        return false;
    }
    result->published = false;
    if (FLT_RADIX != 2 || FLT_MANT_DIG != 24 || FLT_MAX_EXP != 128) {
        return false;
    }

    /* Save flags as well as rounding; suppress host traps during the leaf.
     * Keep the independent saved environment if feholdexcept itself fails. */
    fenv_t saved, held;
    if (fegetenv(&saved) != 0) {
        return false;
    }
    if (feholdexcept(&held) != 0 || fesetround(FE_TONEAREST) != 0) {
        (void)fesetenv(&saved);
        return false;
    }

    /* The game's depth is the arcade's +08 minus 68608. Rebuild the wrapped
     * arcade word, then read it as signed without an out-of-range C cast. */
    uint32_t z0_bits = (uint32_t)z0_q8 + UINT32_C(68608);
    uint32_t z1_bits = (uint32_t)z1_q8 + UINT32_C(68608);
    int32_t z0_word =
        z0_bits <= INT32_MAX ? (int32_t)z0_bits : -1 - (int32_t)(UINT32_MAX - z0_bits);
    int32_t z1_word =
        z1_bits <= INT32_MAX ? (int32_t)z1_bits : -1 - (int32_t)(UINT32_MAX - z1_bits);

    /* 1a1f0..1a22c: four separate conversions come before the subtraction.
     * volatile floats keep every rounding step and the operation order. */
    volatile float x0 = (float)x0_q8;
    volatile float z0 = (float)z0_word;
    volatile float x1 = (float)x1_q8;
    volatile float z1 = (float)z1_word;
    volatile float dx = x1 - x0;
    volatile float dz = z1 - z0;
    volatile float square_x = dx * dx;
    volatile float square_z = dz * dz;
    volatile float square = square_x + square_z;
    volatile float distance = sqrtf(square);
    if (distance < 3000.0f) {
        return fesetenv(&saved) == 0;
    }
    /* The original invalid CVT.W.S result is deliberately unsupported. */
    if (!(distance < 2147483648.0f)) {
        (void)fesetenv(&saved);
        return false;
    }

    /* Preserve1a24c..1a26c, including distance conversion before Z scale. */
    volatile float inverse = 1.0f / distance;
    volatile float normalized_x = inverse * dx;
    volatile float normalized_z = inverse * dz;
    volatile float scaled_x = normalized_x * 256.0f;
    int32_t distance_word = (int32_t)lrintf(distance);
    volatile float scaled_z = normalized_z * 256.0f;
    int32_t axis_x = (int32_t)lrintf(scaled_x);
    int32_t axis_z = (int32_t)lrintf(scaled_z);
    if (fesetenv(&saved) != 0) {
        return false;
    }
    /* The three stores at 00894/0089c/008a4, after restoring the environment. */
    *result = (KiFlatAxis){distance_word, axis_x, axis_z, true};
    return true;
}

static bool axis_original_flat(KiSimulation *simulation, bool *did_publish) {
    if (did_publish) {
        *did_publish = false;
    }
    if (!simulation || simulation->stage != KI1_STAGE_BOXING_GYM) {
        return false;
    }
    const KiFighter *f = simulation->fighters;
    KiFlatAxis result;
    if (!ki_flat_axis_measure(&result, f[0].x_q8, f[0].depth_q8, f[1].x_q8, f[1].depth_q8)) {
        return false;
    }
    if (result.published) {
        simulation->separation_distance_q8 = result.separation_distance_q8;
        simulation->axis_x = result.axis_x;
        simulation->axis_z = result.axis_z;
        if (did_publish) {
            *did_publish = true;
        }
    }
    return true;
}

bool ki_simulation_axis_original_flat(KiSimulation *simulation) {
    return axis_original_flat(simulation, NULL);
}

bool ki_simulation_axis_original_flat_published(KiSimulation *simulation, bool *did_publish) {
    if (!did_publish) {
        return false;
    }
    return axis_original_flat(simulation, did_publish);
}

void ki_simulation_move(KiSimulation *simulation, unsigned p, int32_t delta) {
    KiFighter *fighter = &simulation->fighters[p];
    if (!projected(simulation)) {
        fighter->x_q8 += delta;
        return;
    }
    int32_t x = fighter->motion_axis_x, z = fighter->motion_axis_z;
    if (!x && !z) {
        x = 256;
    }
    int factor = fighter->facing * (p ? -1 : 1);
    x *= factor;
    z *= factor;
    /* 03B5C/03B74 floor before mirroring. Clocked entrances use
     * mirrored depth on all three rooftops, including free walking. */
    if (simulation->planar_world.depth_enabled) {
        fighter->x_q8 += (int32_t)(((int64_t)delta * x) >> 8);
        fighter->depth_q8 += (int32_t)(((int64_t)delta * z) >> 8);
    } else {
        fighter->x_q8 -= (int32_t)((-(int64_t)delta * x) >> 8);
        if (castle_or_chicago_rooftop(simulation) && !simulation->mirror_depth) {
            fighter->depth_q8 += (int32_t)(((int64_t)delta * z) >> 8);
        } else {
            fighter->depth_q8 -= (int32_t)((-(int64_t)delta * z) >> 8);
        }
    }
}

void ki_simulation_clip_viewport(KiSimulation *simulation, unsigned p) {
    if (simulation->planar_world.radius_q8 || simulation->planar_world.unlimited_separation ||
        simulation->planar_world.pair_limit_q8) {
        return; /* Independent world edges below. */
    }
    if (simulation->stage == KI1_STAGE_CANYON || simulation->stage == KI1_STAGE_COLISEUM ||
        (simulation->stage == KI1_STAGE_CASTLE_ROOFTOP ||
         simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ||
         simulation->stage == KI1_STAGE_DESERT_ROOFTOP ||
         simulation->stage == KI1_STAGE_SKY_PLATFORM)) {
        return; /* 020cc skips this. World clipping comes later. */
    }
    KiFighter *fighter = &simulation->fighters[p];
    int32_t prior = fighter->x_q8;
    fighter->x_q8 =
        clamp(prior, simulation->target_x_q8 - 128 * 256, simulation->target_x_q8 + 128 * 256);
    if (fighter->x_q8 != prior) {
        fighter->boundary_hold = 21;
    }
}

static bool fixed_actor_projection(const KiSimulation *simulation) {
    return simulation->stage != KI1_STAGE_CANYON && simulation->stage != KI1_STAGE_COLISEUM &&
           (simulation->stage < KI1_STAGE_CASTLE_ROOFTOP ||
            simulation->stage > KI1_STAGE_SKY_PLATFORM);
}

static void project_actors(KiSimulation *simulation, int32_t *actor_scale) {
    int32_t raw_scale[2] = {0};
    for (unsigned i = 0; i < 2; ++i) {
        int32_t x, y;
        if (!fixed_actor_projection(simulation)) {
            int32_t out[3] = {simulation->fighters[i].screen_x_q16,
                              simulation->fighters[i].screen_y_q16, 0};
            ki_simulation_project_point(simulation, simulation->fighters[i].x_q8,
                                        simulation->fighters[i].elevation_q8,
                                        68608 + simulation->fighters[i].depth_q8, out);
            x = out[0];
            y = out[1];
            raw_scale[i] = out[2];
            unsigned scale = (unsigned)out[2] >> 9;
            simulation->fighters[i].projection_scale =
                (simulation->stage == KI1_STAGE_CASTLE_ROOFTOP ||
                 simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ||
                 simulation->stage == KI1_STAGE_DESERT_ROOFTOP ||
                 simulation->stage == KI1_STAGE_SKY_PLATFORM)
                    ? scale
                : scale < 4096 ? scale
                               : 4096;
        } else {
            ki_projection_q16(simulation->fighters[i].x_q8, simulation->fighters[i].elevation_q8,
                              simulation->camera_x_q8,
                              simulation->camera_y_q8 ? simulation->camera_y_q8 : 218112, &x, &y);
            simulation->fighters[i].projection_scale = 4096;
        }
        x += simulation->fighters[i].jitter_offset * 65536;
        simulation->fighters[i].screen_x = x / 65536.0f;
        simulation->fighters[i].screen_y = y / 65536.0f;
        simulation->fighters[i].screen_x_q16 = x;
        simulation->fighters[i].screen_y_q16 = y;
    }
    if (actor_scale) {
        *actor_scale = ki_projected_actor_sort_scale(raw_scale[0], raw_scale[1]);
    }
    if (simulation->stage == KI1_STAGE_CANYON || simulation->stage == KI1_STAGE_COLISEUM) {
        project_layered_simulation(simulation, simulation->stage_mesh.vertex,
                                   simulation->stage_points, 45);
    }
    simulation->scroll = (unsigned)clamp(simulation->camera_x_q8 / 280, 0, 792);
}

void ki_simulation_project(KiSimulation *simulation) {
    project_actors(simulation, NULL);
}

static void project_from_background_camera(KiSimulation *simulation) {
    simulation->projected_actor_camera = simulation->projected_motion.camera;
    project_actors(simulation, simulation->stage == KI1_STAGE_CASTLE_ROOFTOP
                                   ? &simulation->projected_actor_scale
                                   : NULL);
}

static void tick_jitter(KiSimulation *simulation, bool snap) {
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *fighter = &simulation->fighters[p];
        fighter->jitter_offset = 0;
        if (!snap && fighter->jitter_ticks) {
            fighter->jitter_offset = (--fighter->jitter_ticks & 2) ? 2 : -2;
        }
    }
}

static void update_camera(KiSimulation *simulation, bool snap, KiProjectedOpening opening) {
    if (!opening.pass) {
        tick_jitter(simulation, snap);
    }
    if ((simulation->stage == KI1_STAGE_CASTLE_ROOFTOP ||
         simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ||
         simulation->stage == KI1_STAGE_DESERT_ROOFTOP ||
         simulation->stage == KI1_STAGE_SKY_PLATFORM)) {
        /* 00f70/0111c project actors with the preceding camera. 14138 then
         * advances the background camera/sky using those same world actors. */
        if (!snap && !opening.pass) {
            project_from_background_camera(simulation);
        }
        KiProjectedMotionInput in = {
            .scripted_yaw = opening.scripted_yaw,
            .double_step = opening.double_step,
            .distance = simulation->separation_distance_q8,
            .shake = simulation->stage_shake,
            .graphics_disable = simulation->stage_fall_scene.disabled,
            .ground_height = simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ? 943718 : 917504,
            .origin_height = simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ? 14.4f : 14.0f,
            .origin_limit = simulation->stage == KI1_STAGE_CASTLE_ROOFTOP ? 2.4f : 40.0f,
            .snap = snap};
        for (unsigned p = 0; p < 2; ++p) {
            ki_layered_effect_world_point(simulation->stage, simulation->fighters[p].x_q8,
                                          simulation->fighters[p].elevation_q8,
                                          68608 + simulation->fighters[p].depth_q8, in.actor[p]);
        }
        int32_t fall_distance = 122880;
        if (simulation->stage_fall_ticks) {
            unsigned age = simulation->stage_fall_ticks - 1;
            fall_distance -= age > 185 ? 37000 : (int32_t)age * 200;
        }
        KiProjectedFallInput fall = {simulation->stage_fall_ticks != 0,
                                     simulation->stage_fall_player, fall_distance};
        int ok =
            ki_projected_motion_tick_world(&simulation->projected_motion, &in,
                                           simulation->stage == KI1_STAGE_CASTLE_ROOFTOP    ? 446
                                           : simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ? 455
                                           : simulation->stage == KI1_STAGE_DESERT_ROOFTOP  ? 435
                                                                                            : 73,
                                           simulation->stage == KI1_STAGE_SKY_PLATFORM, &fall);
        assert(ok);
        ki_projected_motion_finish(&simulation->projected_motion);
        if (snap) {
            project_from_background_camera(simulation);
        }
        if (simulation->stage_fall_ticks) {
            const KiProjectedFallParameters *p = ki_projected_fall_parameters(simulation->stage);
            if ((int32_t)lrintf(in.actor[simulation->stage_fall_player][1] * 65536.0f) <=
                p->stop_height) {
                simulation->stage_fall_scene.disabled = 1;
            }
        }
        simulation->camera_x_q8 = -simulation->projected_motion.camera.value[0];
        simulation->camera_y_q8 = simulation->projected_motion.camera.value[1];
        simulation->target_x_q8 =
            (simulation->fighters[0].x_q8 + simulation->fighters[1].x_q8) >> 1;
        return;
    }
    if (simulation->stage == KI1_STAGE_CANYON || simulation->stage == KI1_STAGE_COLISEUM) {
        KiLayeredCameraInput in = {.mode = simulation->stage == KI1_STAGE_COLISEUM,
                                   .zoom_hold = simulation->stage_zoom_hold,
                                   .zoom_ticks = simulation->stage_zoom_ticks,
                                   .shake = simulation->stage_shake,
                                   .snap = snap};
        for (unsigned p = 0; p < 2; ++p) {
            const KiFighter *fighter = &simulation->fighters[p];
            in.x[p] = fighter->x_q8;
            in.z[p] = 68608;
            in.air[p] = fighter->shadow_height_q8;
            in.velocity_y[p] = fighter->velocity_y_q8;
            in.ground[p] = fighter->ground_q8;
        }
        ki_layered_camera_tick_state(&simulation->stage_camera, &in);
        simulation->camera_x_q8 = simulation->stage_camera.camera.value[0];
        simulation->camera_y_q8 = simulation->stage_camera.camera.value[1];
        simulation->target_x_q8 = simulation->stage_camera.target_x;
        if (snap) {
            /* A freshly reset deck has nodes but no vertices from a world tick yet. */
            ki_layered_mesh_publish(&simulation->stage_mesh, in.mode, in.x, in.air);
        }
        ki_simulation_project(simulation);
        return;
    }
    /* 00c48..00c80 indexes original E450 by arena, before actor clipping
     * uses that previous target. Tiger Shrine/Castle Interior stop at682; Mountain Temple at870. */
    static const int32_t flat_camera_limit[16] = {1178, 682, 750, 870,  1004, 0,     0,   0,
                                                  0,    0,   682, 1240, 496,  65536, 714, 960};
    const bool flat = simulation->stage <= KI1_STAGE_INDUSTRIAL_WAREHOUSE;
    assert(flat);
    simulation->target_x_q8 =
        clamp(floor_shift(simulation->fighters[0].x_q8 + simulation->fighters[1].x_q8, 1), 0,
              flat_camera_limit[simulation->stage] * 256);
    if (snap) {
        simulation->camera_x_q8 = simulation->target_x_q8;
    } else {
        simulation->camera_x_q8 +=
            clamp(floor_shift(simulation->target_x_q8 - simulation->camera_x_q8, 3), -1024, 1024);
    }
    ki_simulation_project(simulation);
}

void ki_simulation_camera_tick(KiSimulation *simulation) {
    update_camera(simulation, false, (KiProjectedOpening){0});
}

void ki_simulation_snap_camera(KiSimulation *simulation) {
    update_camera(simulation, true, (KiProjectedOpening){0});
}

void ki_simulation_shake(KiSimulation *simulation, unsigned id) {
    if (id && id <= 8) {
        simulation->shake_id = id;
        simulation->shake_active = true;
        simulation->shake_index = 0;
    }
}

void ki_simulation_shake_clocked(KiSimulation *simulation, unsigned id, unsigned frame_clock) {
    static const int8_t first[] = {2, 3, 3, 6, 1, 4, -1, -1};
    if (!id || id > 8) {
        return;
    }
    ki_simulation_shake(simulation, id);
    simulation->stage_shake = first[id - 1];
    simulation->camera_y_q8 = 218112 + first[id - 1] * 256;
    if (simulation->stage == KI1_STAGE_CANYON || simulation->stage == KI1_STAGE_COLISEUM) {
        simulation->stage_camera.camera.value[1] =
            218112 +
            ki_layered_floor_div((int64_t)(simulation->stage == KI1_STAGE_COLISEUM
                                               ? -2816
                                               : simulation->fighters[0].ground_q8) +
                                     simulation->fighters[1].ground_q8,
                                 2) +
            simulation->stage_shake * 256;
        simulation->camera_y_q8 = simulation->stage_camera.camera.value[1];
    }
    if ((frame_clock & 3) == 0) {
        ++simulation->shake_index;
    }
    ki_simulation_project(simulation);
}

void ki_simulation_shake_now(KiSimulation *simulation, unsigned id) {
    ki_simulation_shake_clocked(simulation, id, simulation->tick + 221);
}

void ki_simulation_reset_fighter(KiFighter *fighter, unsigned player) {
    *fighter = (KiFighter){.character = player,
                           .x_q8 = (player ? 360 : 168) * 256,
                           .facing = player ? -1 : 1,
                           .velocity_y_q8 = -1536,
                           .gravity = 96,
                           .motion_controls = true,
                           .action_mask = 255,
                           .command_mask = 255};
}

void ki_simulation_reset(KiSimulation *simulation) {
    *simulation = (KiSimulation){.stage = KI1_STAGE_MOUNTAIN_TEMPLE,
                                 .camera_x_q8 = 264 * 256,
                                 .target_x_q8 = 264 * 256,
                                 .camera_y_q8 = 218112,
                                 .separation_distance_q8 = 192 * 256};
    for (unsigned p = 0; p < 2; ++p) {
        ki_simulation_reset_fighter(&simulation->fighters[p], p);
    }
    ki_simulation_project(simulation);
}

static void layered_reset(KiSimulation *simulation, unsigned stage) {
    simulation->stage = stage;
    simulation->stage_camera = (KiLayeredCameraRig){0};
    simulation->stage_zoom_hold = simulation->stage_zoom_ticks = 0;
    simulation->stage_shake = 0;
    ki_layered_camera_reset_state(&simulation->stage_camera.camera);
    simulation->stage_mesh = (KiLayeredMesh){0};
    ki_layered_mesh_reset_state(&simulation->stage_mesh, stage == KI1_STAGE_COLISEUM ? 2.8f : 5.0f);
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *fighter = &simulation->fighters[p];
        fighter->x_q8 = p ? 32768 : -32768;
        fighter->elevation_q8 =
            stage == KI1_STAGE_COLISEUM
                ? 1
                : ki_canyon_ground_sample(fighter->x_q8, simulation->stage_mesh.node, 1);
        fighter->ground_q8 = 1;
        if (stage == KI1_STAGE_CANYON) {
            int32_t rest = ki_canyon_ground_sample(fighter->x_q8, simulation->stage_mesh.node, 11);
            fighter->ground_q8 = rest - ki_layered_floor_div(rest, 4);
        }
        fighter->shadow_height_q8 = 0;
        simulation->prior_fighters[p] = *fighter;
    }
    simulation->camera_x_q8 = simulation->target_x_q8 = 0;
    simulation->camera_y_q8 = 218112;
    simulation->separation_distance_q8 = 65536;
    ki_simulation_project(simulation);
}

void ki_simulation_coliseum_reset(KiSimulation *simulation) {
    layered_reset(simulation, 20);
}

void ki_simulation_canyon_reset(KiSimulation *simulation) {
    layered_reset(simulation, 5);
}

static void projected_reset(KiSimulation *simulation, unsigned stage) {
    ki_projected_fall_scene_reset(&simulation->stage_fall_scene);
    simulation->stage = (uint8_t)stage;
    simulation->stage_zoom_hold = simulation->stage_zoom_ticks = 0;
    simulation->stage_shake = 0;
    KiProjectedMotion *m = &simulation->projected_motion;
    /* The shared d300/d344 camera setup plus the stage's 13d90. Origin, sky and
     * wobble are kept on purpose; a cold KiGame reset starts them at zero. */
    m->camera.value[0] = 0;
    m->camera.value[1] = 939008;
    m->camera.value[2] = 0;
    m->camera.value[7] = 1966080;
    m->camera.value[8] = m->camera.value[9] = 524288;
    m->camera.value[10] = m->camera.value[11] = 0;
    m->camera.value[12] = 31;
    ki_projected_motion_reset9(m);
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *fighter = &simulation->fighters[p];
        fighter->x_q8 = p ? 24576 : -24576;
        fighter->elevation_q8 = fighter->ground_q8 = fighter->shadow_height_q8 = 0;
        simulation->prior_fighters[p] = *fighter;
        simulation->previous_world[p][0] = fighter->x_q8;
        simulation->previous_world[p][1] = fighter->depth_q8;
    }
    simulation->separation_distance_q8 = 49152;
    simulation->camera_x_q8 = simulation->target_x_q8 = 0;
    /* Set the usual orientation before the actors first appear. The arcade's
     * entrance timing is not modelled. */
    ki_simulation_camera_tick(simulation);
    simulation->projected_actor_camera = m->camera;
    project_actors(simulation,
                   stage == KI1_STAGE_CASTLE_ROOFTOP ? &simulation->projected_actor_scale : NULL);
}

void ki_simulation_castle_rooftop_reset(KiSimulation *simulation) {
    projected_reset(simulation, 6);
}

void ki_simulation_chicago_rooftop_reset(KiSimulation *simulation) {
    projected_reset(simulation, 7);
}

void ki_simulation_desert_rooftop_reset(KiSimulation *simulation) {
    projected_reset(simulation, 8);
}

void ki_simulation_sky_platform_reset(KiSimulation *simulation) {
    projected_reset(simulation, 9);
}

int32_t ki_simulation_ground_at(const KiSimulation *simulation, int32_t x_q8, int32_t z_q8,
                                int32_t rest_q8) {
    if ((simulation->stage == KI1_STAGE_CASTLE_ROOFTOP ||
         simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ||
         simulation->stage == KI1_STAGE_DESERT_ROOFTOP ||
         simulation->stage == KI1_STAGE_SKY_PLATFORM)) {
        /* 08550: Sky Platform square interior uses strict signed X/Z>>8 bounds305.
         * Ordinary world clipping is narrower272; destruction/drop remains open. */
        int32_t x = (-x_q8) >> 8, z = (68608 - z_q8) >> 8;
        int bound = simulation->stage == KI1_STAGE_CASTLE_ROOFTOP    ? 593
                    : simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ? 561
                    : simulation->stage == KI1_STAGE_DESERT_ROOFTOP  ? 433
                                                                     : 305;
        return x > -bound && x < bound && z > -bound && z < bound ? 0 : -16777216;
    }
    if (simulation->stage == KI1_STAGE_CASTLE_INTERIOR) {
        /* 08648–0867c: Castle Interior left stairs use world X, including both
         * 0xc00 step offsets before the original unsigned divide by three. */
        int32_t distance = -0x6600 - x_q8;
        if (distance < 0) {
            return 0;
        }
        distance += 0xc00;
        if (distance >= 0x3800) {
            distance += 0xc00;
        }
        return distance / 3;
    }
    return simulation->stage == KI1_STAGE_CANYON
               ? ki_canyon_ground_sample(x_q8, simulation->stage_mesh.node, 1)
               : rest_q8;
}

int32_t ki_simulation_ground(const KiSimulation *simulation, unsigned p) {
    const KiFighter *fighter = &simulation->fighters[p];
    if (simulation->stage_fall_ticks && simulation->stage_fall_player == p) {
        return -16777216;
    }
    return fighter->ground_drop_q8
               ? fighter->elevation_q8 - fighter->ground_drop_q8
               : ki_simulation_ground_at(simulation, fighter->x_q8, 68608 + fighter->depth_q8,
                                         fighter->ground_q8);
}

/* Projected world coordinates mirror the original X/Z. Preserve the source's
 * signed shifts and low32 product before mirroring back (0896c/08a30/08aac).
 * A floor shift directly in native coordinates rounds the opposite way. */
static int32_t projected_midpoint(int32_t a, int32_t b) {
    return (int32_t)(0u - (uint32_t)((int32_t)(0u - (uint32_t)a - (uint32_t)b) >> 1));
}

static int32_t projected_segment(int32_t at, int32_t prior, int32_t axis, int32_t other_prior,
                                 int32_t other, bool mirrored) {
    int32_t denominator = (int32_t)((uint32_t)prior - (uint32_t)axis);
    if (!denominator) {
        return other;
    }
    int32_t numerator = (int32_t)(((uint32_t)prior - (uint32_t)at) << 12);
    int32_t ratio = (int32_t)((int64_t)numerator / denominator);
    const uint32_t origin = (uint32_t)other_prior, target = (uint32_t)other;
    const uint32_t delta = mirrored ? origin - target : target - origin;
    const int32_t product = (int32_t)((uint32_t)ratio * delta);
    return (int32_t)(mirrored ? origin - (uint32_t)(product >> 12)
                              : origin + (uint32_t)(product >> 12));
}

/* Cap the mover's distance, then apply the KI1 reaction carry at stage edges. */
KI_ALWAYS_INLINE void world_pair_limit_tick(KiSimulation *simulation, unsigned p, unsigned flags,
                                            KiFighter *fighter) {
    const KiPlanarWorld *world = &simulation->planar_world;
    KiFighter *other = &simulation->fighters[1 - p];
    int32_t limit = (int32_t)world->pair_limit_q8;
    int32_t carry_z = 0;
    if (world->depth_enabled) {
        float dx = (float)((int64_t)fighter->x_q8 - other->x_q8);
        float dz = (float)((int64_t)fighter->depth_q8 - other->depth_q8);
        float distance = sqrtf(dx * dx + dz * dz);
        if (distance > (float)limit) {
            float scale = (float)limit / distance;
            fighter->x_q8 = other->x_q8 + (int32_t)lrintf(dx * scale);
            fighter->depth_q8 = other->depth_q8 + (int32_t)lrintf(dz * scale);
        }
    } else {
        fighter->x_q8 = clamp(fighter->x_q8, other->x_q8 - limit, other->x_q8 + limit);
    }
    /* Use the same wall at every height, as in KI1. Only the movement lost
     * at the wall carries into the opponent. The pair cap still stops the mover alone.
     * The wall comes before the depth range, which depends on the X distance:
     * the other way round, the opponent's next tick would move the opponent. */
    int32_t prior_x = fighter->x_q8;
    fighter->x_q8 = ki_planar_world_edge(world, prior_x, 0, &fighter->boundary_hold);
    if (world->depth_enabled) {
        if (world->depth_slot != 9) {
            int32_t range = (int32_t)(((int64_t)abs(other->x_q8 - fighter->x_q8) * 160) >> 8);
            fighter->depth_q8 =
                clamp(fighter->depth_q8, other->depth_q8 - range, other->depth_q8 + range);
        }
        KiPlanarWorld zlimit = *world;
        zlimit.lower_x = world->lower_z;
        zlimit.upper_x = world->upper_z;
        int32_t prior_z = fighter->depth_q8;
        fighter->depth_q8 = ki_planar_world_edge(&zlimit, prior_z, 0, &fighter->boundary_hold);
        carry_z = fighter->depth_q8 - prior_z;
    }
    if ((flags & 0x18) && simulation->separation_distance_q8 < 0x9201) {
        int factor = flags & 8 ? 2 : 1;
        other->x_q8 += (fighter->x_q8 - prior_x) * factor;
        other->depth_q8 += carry_z * factor;
    }
}

/* A planar world with a radius, or unlimited KI2 spacing: the radius and pair
 * depth, then the edges, and the close carry onto the other fighter. */
KI_ALWAYS_INLINE void world_radius_tick(KiSimulation *simulation, unsigned p, unsigned flags,
                                        KiFighter *fighter) {
    KiPlanarWorld *world = &simulation->planar_world;
    if (!world->unlimited_separation) {
        if (world->depth_enabled) {
            ki_planar_world_radius_xz(world, &fighter->x_q8, &fighter->depth_q8, simulation->axis_x,
                                      simulation->axis_z, p);
        } else {
            fighter->x_q8 = ki_planar_world_radius(world, fighter->x_q8, simulation->axis_x, p);
        }
        if (world->depth_enabled && world->depth_slot != 9) {
            /* Original fc64..fccc limits pair depth to five eighths of X
             * separation, before the stage edges. Sky Platform explicitly skips it. */
            const KiFighter *other = &simulation->fighters[1 - p];
            int32_t range = (int32_t)(((int64_t)abs(other->x_q8 - fighter->x_q8) * 160) >> 8);
            fighter->depth_q8 =
                clamp(fighter->depth_q8, other->depth_q8 - range, other->depth_q8 + range);
        }
    } /* Unlimited KI2 spacing omits radius and pair-depth constraints. */
    int32_t prior = fighter->x_q8, prior_z = fighter->depth_q8;
    int32_t carry_x = 0;
    fighter->x_q8 =
        ki_planar_world_edge(world, prior, fighter->shadow_height_q8, &fighter->boundary_hold);
    if (world->depth_enabled) {
        const int32_t *previous = simulation->previous_world[p];
        if (fighter->x_q8 != prior && abs(simulation->axis_x) * 3 >= abs(simulation->axis_z)) {
            fighter->depth_q8 =
                ki_planar_world_segment(fighter->x_q8, previous[0], prior, previous[1], prior_z);
            carry_x = prior - fighter->x_q8;
        } else {
            KiPlanarWorld zlimit = *world;
            zlimit.lower_x = world->lower_z;
            zlimit.upper_x = world->upper_z;
            fighter->depth_q8 = ki_planar_world_edge(&zlimit, prior_z, fighter->shadow_height_q8,
                                                     &fighter->boundary_hold);
            /* Original ff14 jumps directly to the return after storing
             * clipped Z. The later Z-segment/carry block is bypassed. */
        }
    } else {
        carry_x = prior - fighter->x_q8;
    }
    if (!world->unlimited_separation && (flags & 0x18) &&
        simulation->separation_distance_q8 < 0x9201) {
        int32_t correction = carry_x;
        if (flags & 8) {
            correction += correction >> 1;
        }
        simulation->fighters[1 - p].x_q8 -= correction;
    }
}

/* The rooftops and Sky Platform: rounded corners, a fall off an eligible edge,
 * segment intersection and the close carry. */
KI_ALWAYS_INLINE void world_projected_tick(KiSimulation *simulation, unsigned p, unsigned flags,
                                           KiFighter *fighter) {
    int bound = simulation->stage == KI1_STAGE_CASTLE_ROOFTOP    ? 143360
                : simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ? 131072
                : simulation->stage == KI1_STAGE_DESERT_ROOFTOP  ? 102400
                                                                 : 69632;
    int corner = simulation->stage <= KI1_STAGE_CHICAGO_ROOFTOP  ? 114688
                 : simulation->stage == KI1_STAGE_DESERT_ROOFTOP ? 98304
                                                                 : 65536;
    int32_t x = fighter->x_q8, z = fighter->depth_q8, oldx = x, oldz = z;
    int diagonal_x = abs(z) >= corner, diagonal_z = abs(x) >= corner;
    int bx = bound - (diagonal_x ? abs(z) - corner : 0),
        bz = bound - (diagonal_z ? abs(x) - corner : 0);
    int32_t cx = clamp(x, -bx, bx), cz = clamp(z, -bz, bz);
    if (simulation->stage_fall_ticks && simulation->stage_fall_player == p) {
        return;
    }
    if (simulation->stage_fall_eligible == p + 1 && (flags & 16) && (cx != x || cz != z)) {
        simulation->stage_fall_ticks = 1;
        simulation->stage_fall_player = p;
        fighter->velocity_y_q8 += 768;
        if (fighter->velocity_y_q8 < 1280) {
            fighter->velocity_y_q8 = 1280;
        }
        fighter->impact_speed_q8 = 1280;
        fighter->impact_decay_q8 = 9;
        return;
    }
    /* 08914–08b28 rounded corners, segment intersection and close carry.
     * The segment starts at this actor's previous physical point. */
    int32_t carry_x = 0, carry_z = 0;
    const int32_t *prior = simulation->previous_world[p];
    if (cx != x) {
        fighter->boundary_hold = 21;
        if (diagonal_x) {
            x = projected_midpoint(cx, x);
        } else {
            x = cx;
            if (abs(simulation->axis_x) * 3 >= abs(simulation->axis_z)) {
                z = projected_segment(x, prior[0], oldx, prior[1], z,
                                      !castle_or_chicago_rooftop(simulation));
                carry_x = oldx - x;
                goto projected_done;
            }
        }
    } else if (x <= -bx || x >= bx) {
        fighter->boundary_hold = 21;
    }
    bz = bound - (abs(oldx) >= corner ? abs(oldx) - corner : 0);
    cz = clamp(z, -bz, bz);
    if (cz != z) {
        fighter->boundary_hold = 21;
        if (diagonal_z) {
            z = castle_or_chicago_rooftop(simulation) ? (int32_t)(((int64_t)cz + z) >> 1)
                                                      : projected_midpoint(cz, z);
        } else {
            z = cz;
            if (abs(simulation->axis_z) * 3 >= abs(simulation->axis_x)) {
                x = projected_segment(z, prior[1], oldz, prior[0], x, true);
                carry_z = oldz - z;
            }
        }
    } else if (z <= -bz || z >= bz) {
        fighter->boundary_hold = 21;
    }
projected_done:
    fighter->x_q8 = x;
    fighter->depth_q8 = z;
    if ((flags & 0x18) && simulation->separation_distance_q8 < 0x9201) {
        int factor = flags & 8 ? 2 : 1;
        simulation->fighters[1 - p].x_q8 -= carry_x * factor;
        simulation->fighters[1 - p].depth_q8 -= carry_z * factor;
    }
}

void ki_simulation_world_tick(KiSimulation *simulation, unsigned p, unsigned flags) {
    KiFighter *fighter = &simulation->fighters[p];
    int32_t unclamped = fighter->x_q8;
    if (simulation->planar_world.pair_limit_q8) {
        world_pair_limit_tick(simulation, p, flags, fighter);
    } else if (simulation->planar_world.radius_q8 ||
               simulation->planar_world.unlimited_separation) {
        world_radius_tick(simulation, p, flags, fighter);
    } else if (simulation->stage == KI1_STAGE_CANYON) {
        ki_canyon_world_tick(&fighter->x_q8, &simulation->fighters[1 - p].x_q8, &fighter->ground_q8,
                             &fighter->boundary_hold, flags, simulation->separation_distance_q8,
                             simulation->stage_mesh.node);
    } else if (simulation->stage == KI1_STAGE_COLISEUM) {
        ki_coliseum_world_tick(&fighter->x_q8, &simulation->fighters[1 - p].x_q8,
                               &fighter->ground_q8, &fighter->boundary_hold, flags,
                               simulation->separation_distance_q8);
    } else if ((simulation->stage == KI1_STAGE_CASTLE_ROOFTOP ||
                simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ||
                simulation->stage == KI1_STAGE_DESERT_ROOFTOP ||
                simulation->stage == KI1_STAGE_SKY_PLATFORM)) {
        world_projected_tick(simulation, p, flags, fighter);
    } else {
        ki_simulation_clip_viewport(simulation, p);
        if ((flags & 0x18) && simulation->separation_distance_q8 < 0x9201) {
            simulation->fighters[1 - p].x_q8 += (fighter->x_q8 - unclamped) * ((flags & 8) ? 2 : 1);
        }
    }
}
