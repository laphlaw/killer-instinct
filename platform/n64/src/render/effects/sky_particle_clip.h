#pragma once

#include "core/render/layered_projection.h"
#include "projectile_impact_draw.h"
#include <stdlib.h>

typedef struct {
    float x, y, z, bias;
} KiSkyParticlePlane;

typedef struct {
    KiSkyParticlePlane planes[4];
} KiSkyParticleClip;

static KiSkyParticlePlane sky_particle_plane(const float angle[4], const float eye[3], float axis,
                                             float depth, float padding, bool vertical) {
    const float cx = angle[0], sx = angle[1], cy = angle[2], sy = angle[3];
    const float x = (vertical ? axis * sy * sx : axis * cx) + depth * cy * sx;
    const float y = (vertical ? axis * cy : 0.0f) - depth * sy;
    const float z = (vertical ? axis * sy * cx : -axis * sx) + depth * cy * cx;
    const float unit = 0.0000152f;
    return (KiSkyParticlePlane){-x * unit, y * unit, -z * unit,
                                -x * eye[0] + y * (14.0f - eye[1]) +
                                    z * (68608.0f * unit - eye[2]) - padding};
}

/* Multiply each viewport inequality by depth before folding in the Sky world
 * transform. The planes reject sprites without dividing or rounding their
 * projected coordinates. Each side reserves the full sprite extent and extra
 * room for quantization in the world transform and the pixel rasterizer. */
static void sky_particle_clip_prepare(KiSkyParticleClip *clip, const KiLayeredCamera *camera,
                                      const KiGroup6Frame *shape) {
    const int32_t *q = camera->value;
    const float unit = 1.0f / 65536.0f;
    const float angle[] = {ki_layered_source_cos(q[4] * unit), ki_layered_source_sin(q[4] * unit),
                           ki_layered_source_cos(q[5] * unit), ki_layered_source_sin(q[5] * unit)};
    const float distance = q[3] * unit;
    const float eye[] = {q[0] * unit - distance * angle[1] * angle[2],
                         q[1] * unit + distance * angle[3],
                         q[2] * unit - distance * angle[0] * angle[2]};
    const float ox = 160.0f + q[10] * unit, oy = 128.0f + q[11] * unit;
    const float focal = q[7] * unit, magnification = focal * (q[8] * unit);
    const float horizontal = (GROUP6_WIDTH + abs(shape->origin_x)) * (focal / 64.0f) + 8.0f;
    const float vertical = (GROUP6_HEIGHT + abs(shape->origin_y)) * (focal / 64.0f) + 8.0f;
    clip->planes[0] = sky_particle_plane(angle, eye, magnification, ox - 324.0f, horizontal, false);
    clip->planes[1] = sky_particle_plane(angle, eye, -magnification, -ox - 4.0f, horizontal, false);
    clip->planes[2] = sky_particle_plane(angle, eye, -magnification, oy - 244.0f, vertical, true);
    clip->planes[3] = sky_particle_plane(angle, eye, magnification, -oy - 4.0f, vertical, true);
}

static bool sky_particle_outside(const KiSkyParticleClip *clip, const KiParticle *particle) {
    const float x = particle->x, y = particle->y, z = particle->z;
    for (unsigned i = 0; i < 4; ++i) {
        const KiSkyParticlePlane *plane = &clip->planes[i];
        if (x * plane->x + y * plane->y + z * plane->z + plane->bias > 0.0f) {
            return true;
        }
    }
    return false;
}
