#pragma once

#include <stdbool.h>
#include "core/render/projected_scene.h"
#include "core/stages.h"

static inline bool ki_chicago_rooftop_fall_point(float x, float z_to_y, float z_to_depth, float dy,
                                                 float cy, float sy, float focal, float scale,
                                                 float ox, float oy, int32_t out[3],
                                                 bool retain_size) {
    const float depth = z_to_depth - dy * sy;
    if (depth < 0.05f) {
        return false;
    }
    const float vy = z_to_y + dy * cy;
    const float size = (focal / depth) * 65536.0f;
    const float px = (x * size) * scale + ox;
    const float py = oy - (vy * size) * scale;
    if (!(fabsf(px) < 144500000.0f && fabsf(py) < 144500000.0f && size >= 0.0f &&
          size < 144500000.0f)) {
        return false;
    }
    out[0] = (int32_t)lrintf(px);
    out[1] = (int32_t)lrintf(py);
    if (retain_size) {
        out[2] = (int32_t)lrintf(size);
    }
    return true;
}

/* The two projections in the simulation tick share everything except eye Y.
 * The final projection supplies the retained X/Y whenever it writes them.
 * Rejected points keep the base projection's X/Y, or the previous tick's
 * coordinates when the base projection rejects the point too. */
static inline void ki_chicago_rooftop_fall_project_tick(KiProjectedScene7 *scene,
                                                        KiProjectedMotion *motion) {
    const int32_t *q = motion->camera.value;
    const KiProjectedFallParameters *fall = ki_projected_fall_parameters(KI1_STAGE_CHICAGO_ROOFTOP);
    const int32_t final_y = q[1] + fall->background_repeats * fall->camera_y_offset;
    const float unit = 1.0f / 65536.0f;
    const float cx = ki_layered_source_cos((float)q[4] * unit);
    const float sx = ki_layered_source_sin((float)q[4] * unit);
    const float cy = ki_layered_source_cos((float)q[5] * unit);
    const float sy = ki_layered_source_sin((float)q[5] * unit);
    const float distance = (float)q[3] * unit;
    const float x = (float)q[0] * unit - (distance * sx) * cy;
    const float z = (float)q[2] * unit - (distance * cx) * cy;
    const float base_y = (float)q[1] * unit + distance * sy;
    const float last_y = (float)final_y * unit + distance * sy;
    const float focal = (float)q[7] * unit;
    const float scale = (float)q[8] * unit;
    const float ox = (float)q[10] + 10485760.0f;
    const float oy = (float)q[11] + 8388608.0f;

    for (unsigned i = 0; i < KI_CHICAGO_ROOFTOP_POINTS; ++i) {
        const float *world = scene->world[i];
        int32_t *out = scene->projected[i];
        const float dx = world[0] - x;
        const float dz = world[2] - z;
        const float vx = dx * cx - dz * sx;
        const float rz = dx * sx + dz * cx;
        const float z_to_y = rz * sy;
        const float z_to_depth = rz * cy;
        if (!ki_chicago_rooftop_fall_point(vx, z_to_y, z_to_depth, world[1] - last_y, cy, sy, focal,
                                           scale, ox, oy, out, true)) {
            out[2] = 0;
            ki_chicago_rooftop_fall_point(vx, z_to_y, z_to_depth, world[1] - base_y, cy, sy, focal,
                                          scale, ox, oy, out, false);
        }
    }
    motion->origin[0] = x;
    motion->origin[1] = last_y;
    motion->origin[2] = z;
}
