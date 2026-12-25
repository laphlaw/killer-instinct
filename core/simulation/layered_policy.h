#pragma once

/* Layered stage work inside the simulation. The N64 game uses
 * platform/n64/src/policy/game/core/simulation/layered_policy.h instead. */
#define project_layered_simulation(sim, vertices, output, count)                                   \
    ki_layered_project_count(&(sim)->stage_camera.camera, vertices, output, count)

/* False leaves the mesh tick to the caller. */
static inline bool planar_mesh_tick(KiSimulation *simulation, const int32_t x[2],
                                    const int32_t air[2]) {
    (void)simulation;
    (void)x;
    (void)air;
    return false;
}
