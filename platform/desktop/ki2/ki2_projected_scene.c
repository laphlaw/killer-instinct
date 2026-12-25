#include "ki2_projected_scene.h"
#include "ki2_ultra_camera.h"
#include "ki2_stages.h"
#include <stdlib.h>
#include <string.h>

/* The source polynomials in layered_projection.h have identical float
 * coefficients/order in KI2's1be60/1bf2c and262dc/263a8. No libm sine/cosine. */
static int32_t signed32(uint32_t x) {
    int32_t v;
    memcpy(&v, &x, 4);
    return v;
}

static int32_t add(int32_t a, int32_t b) {
    return signed32((uint32_t)a + (uint32_t)b);
}

static int32_t sub(int32_t a, int32_t b) {
    return signed32((uint32_t)a - (uint32_t)b);
}

static int32_t sine(int32_t angle) {
    float x = (float)((uint32_t)angle & 4095) * 0.0015339808305725455f;
    return (int32_t)lrintf(ki_layered_source_sin(x) * 65536.0f);
}

static int32_t cosine(int32_t angle) {
    float x = (float)((uint32_t)angle & 4095) * 0.0015339808305725455f;
    return (int32_t)lrintf(ki_layered_source_cos(x) * 65536.0f);
}

int32_t ki2_projected_fighter_distance(const int32_t raw[2][2], int32_t retained) {
    float dx = (float)raw[1][0] - (float)raw[0][0], dz = (float)raw[1][1] - (float)raw[0][1];
    float xx = dx * dx, zz = dz * dz, distance = sqrtf(xx + zz);
    if (distance < 3000.0f) {
        return retained;
    }
    return (int32_t)lrintf(distance);
}

int ki2_projected_camera_advance(Ki2ProjectedScene *s, const Ki2ProjectedAsset *a,
                                 const Ki2ProjectedConstants *c, const Ki2ProjectedInput *in,
                                 const float vector[3]) {
    if (!s || !a || !c || !in || !vector || in->high_launch > 1 || in->camera_mode > 1 ||
        in->active > 1 || in->hold_target > 255 || in->shake < -128 || in->shake > 127) {
        return 0;
    }
    if (in->hold_target < 2) {
        for (unsigned j = 0; j < 3; ++j) {
            s->target[j] = add(in->world[0][j], in->world[1][j]) >> 1;
        }
    }
    int32_t dx = sub(in->world[1][0], in->world[0][0]), dz = sub(in->world[1][2], in->world[0][2]);
    if (in->separation > 8192 && (dx || dz)) {
        uint32_t ax = dx < 0 ? 0u - (uint32_t)dx : (uint32_t)dx,
                 az = dz < 0 ? 0u - (uint32_t)dz : (uint32_t)dz;
        int angle = 90;
        if (ax) {
            int64_t ratio = ((uint64_t)az << 16) / ax;
            for (angle = 0; angle < 90; ++angle) {
                if (ratio < c->angle_threshold[angle]) {
                    break;
                }
            }
        }
        if (dx < 0) {
            if (dz < 0) {
                angle = 360 - angle;
            }
        } else {
            angle = dz < 0 ? angle + 180 : 180 - angle;
        }
        angle = add(angle, s->flip);
        if (angle >= 360) {
            angle -= 360;
        }
        int delta = sub(angle, s->heading);
        if (delta < -179) {
            delta += 360;
        }
        if (delta >= 181) {
            delta -= 360;
        }
        if (delta < 0) {
            delta = -delta;
        }
        if (delta >= 90) {
            s->flip = s->flip ? 0 : 180;
        } else {
            if (angle < 0) {
                angle += 360;
            }
            if (angle >= 360) {
                angle -= 360;
            }
            s->heading = angle;
        }
    }
    int32_t rotation = s->rotation;
    if (rotation <= 0) {
        do {
            rotation = add(rotation, 411774);
        } while (rotation < 0);
    } else {
        while (rotation >= 411774) {
            rotation = sub(rotation, 411774);
        }
    }
    s->rotation_mod = rotation;
    s->target[0] = ki_layered_bounded(s->target[0], -131072, 131072);
    if (a->source_id == KI2_STAGE_DOCK) {
        s->bob_phase = (s->bob_phase + 16) & 4095;
        s->target[0] = add(s->target[0], sine(s->bob_phase) >> 5);
        s->bob = sine((s->bob_phase * 2) & 4095) >> 6;
    }
    KiLayeredCamera prior = s->rig;
    int32_t *q = s->rig.value;
    q[5] = 0;
    q[1] = add(add(in->shake * 256, s->bob), 25596);
    q[0] = in->snap ? s->target[0] : add(q[0], sub(s->target[0], q[0]) >> 3);
    q[2] = in->snap ? s->target[2] : add(q[2], sub(s->target[2], q[2]) >> 3);
    int32_t distance = in->separation < 61304 ? 61304 : in->separation;
    int32_t old = in->launch ? ki2_launch_camera_distance(in->launch, q[3]) : q[3];
    if (in->camera_mode && a->source_id == KI2_STAGE_DUNGEON) {
        old = add(old, 4096);
    }
    int32_t change = sub(distance, old) >> 3, limit = old >> 6;
    if (limit < 2001) {
        limit = 2000;
    }
    limit = -limit;
    if (change < 0 && change < limit) {
        change = limit;
    }
    q[3] = in->snap ? distance : add(old, change);
    int32_t desired = signed32((uint32_t)s->heading * 1143u), delta = sub(desired, s->rotation_mod);
    if (delta < -205886) {
        delta = add(delta, 411774);
    } else if (delta >= 205888) {
        delta = sub(delta, 411774);
    }
    int32_t velocity = add(s->angular_velocity, sub(delta >> 5, s->angular_velocity) >> 4);
    s->angular_velocity = in->snap ? 0 : velocity;
    velocity = ki_layered_bounded(velocity, -6882, 6882);
    s->rotation = in->snap ? desired : add(s->rotation, velocity);
    q[4] = s->rotation;
    s->camera.yaw = -(s->rotation / 100);
    s->camera.sine = sine(s->camera.yaw);
    s->camera.cosine = cosine(s->camera.yaw);
    float factor;
    memcpy(&factor, &a->settings[0], 4);
    if (in->launch) {
        ki2_launch_camera_apply(in->launch, &s->rig, &prior, in->world, in->high_launch, 0);
    } else {
        (void)ki2_ultra_camera_follow(&s->rig, &prior, in->world, in->high_launch,
                                      prior.value[5] != 0);
    }
    float snapped[3];
    if (in->snap) {
        ki2_projected_camera_vector(&s->rig, snapped);
        vector = snapped;
    }
    s->camera.pitch = in->snap ? q[5] : prior.value[5];
    /* At the new angle mesh/props use the same preceding rig as the actors.
     * Preserve the source yaw-update ordering for every ordinary view. */
    if (s->camera.pitch) {
        s->camera.yaw = -((in->snap ? q[4] : prior.value[4]) / 100);
        s->camera.sine = sine(s->camera.yaw);
        s->camera.cosine = cosine(s->camera.yaw);
    }
    s->camera.x = add((int32_t)lrintf(vector[0] * factor), (int32_t)a->settings[1]);
    s->camera.y = add((int32_t)lrintf(vector[1] * factor), (int32_t)a->settings[2]);
    s->camera.z = add((int32_t)lrintf(vector[2] * factor), (int32_t)a->settings[3]);
    s->backdrop.target_x = s->target[0];
    s->backdrop.distance = q[3];
    return 1;
}

void ki2_projected_scene_reset(Ki2ProjectedScene *s, const Ki2ProjectedAsset *a,
                               const Ki2ProjectedConstants *c) {
    if (!s || !a || !c) {
        return;
    }
    unsigned counter = (s->entrance + 1) & 255;
    unsigned entrance = counter;
    if (a->source_id == KI2_STAGE_DOCK) {
        entrance &= 2;
    }
    entrance &= 3;
    uint32_t preserved = (uint32_t)s->rig.value[12] & 0xff000000u;
    /* Original EBC2/EBC4 are outside00418's cleared range and are not
     * written by1c390/15b38. Retain the global Dock bob across resets,
     * including another projected stage while Dock's phase is idle. */
    uint16_t bob_phase = s->bob_phase;
    int32_t bob = s->bob, scroll = s->backdrop.scroll_counter;
    Ki2ProjectedObjects objects = s->objects;
    memset(s, 0, sizeof *s);
    s->objects = objects;
    s->entrance = (uint8_t)counter;
    s->bob_phase = bob_phase;
    s->bob = bob;
    /* EB1C is also outside00418 and untouched by the constructor; EB08's
     * movie phase is explicitly cleared at1c444 and remains zero above. */
    s->backdrop.scroll_counter = scroll;
    /* Original1c390 constructor is followed by15b38's runtime6 initializer.
     * Its starting Y is6400 (rather than KI1's35400), with31 actor points.
     * SH count/SB flag leave the final high byte intact. */
    s->rig = (KiLayeredCamera){{0, 25600, 0, 0, 0, 0, 0, 1966080, 524288, 524288, 0, 0, 31}};
    s->rig.value[12] = signed32(preserved | 31u);
    s->rig.value[3] = c->entrance[entrance][0];
    s->rotation = c->entrance[entrance][1];
    s->actor_rig = s->rig;
    ki2_projected_objects_reset(&s->objects, a);
    s->initialized = 1;
}

void ki2_projected_camera_vector(const KiLayeredCamera *rig, float out[3]) {
    const int32_t *q = rig->value;
    const float unit = 1.0f / 65536.0f;
    float cx = ki_layered_source_cos((float)q[4] * unit),
          sx = ki_layered_source_sin((float)q[4] * unit),
          cy = ki_layered_source_cos((float)q[5] * unit),
          sy = ki_layered_source_sin((float)q[5] * unit), d = (float)q[3] * unit;
    float value[3] = {(float)q[0] * unit - (d * sx) * cy, (float)q[1] * unit + d * sy,
                      (float)q[2] * unit - (d * cx) * cy};
    memcpy(out, value, sizeof value);
}

int ki2_projected_scene_step(Ki2ProjectedScene *s, const Ki2ProjectedAsset *a,
                             const Ki2ProjectedConstants *c, const Ki2ProjectedInput *in) {
    if (!s || !a || !c || !in || !s->initialized) {
        return 0;
    }
    s->actor_rig = s->rig;
    float vector[3];
    ki2_projected_camera_vector(&s->rig, vector);
    /* Source object prepass precedes camera; command updates follow camera. */
    if (in->active) {
        for (unsigned i = 0; i < a->command_count; ++i) {
            if (!ki2_projected_object_command_advance(&s->objects, a, c, i)) {
                return 0;
            }
        }
        s->backdrop.scroll_counter = sub(s->backdrop.scroll_counter, 1);
        s->backdrop.movie_phase = (s->backdrop.movie_phase + 1) % 80;
    }
    if (!ki2_projected_camera_advance(s, a, c, in, vector)) {
        return 0;
    }
    if (in->snap) {
        s->actor_rig = s->rig;
    }
    ki2_projected_backdrop_advance(a, &s->backdrop);
    return ki2_projected_objects_advance(&s->objects, a, c, &s->camera, 0);
}

typedef struct {
    const Ki2ProjectedScene *s;
    const Ki2ProjectedAsset *a;
    const Ki2ProjectedConstants *c;
    int (*actors)(uint16_t *, void *);
    void *context;
} Draw;

static int objects(uint16_t *p, unsigned command, void *context) {
    Draw *d = context;
    return ki2_projected_object_command_draw(p, &d->s->objects, d->a, d->c, &d->s->camera,
                                             &d->s->backdrop, command);
}

static int actors(uint16_t *p, void *context) {
    Draw *d = context;
    return !d->actors || d->actors(p, d->context);
}

int ki2_projected_scene_draw_memory(uint16_t pixels[76800], const Ki2ProjectedScene *s,
                                    const Ki2ProjectedAsset *a, const Ki2ProjectedConstants *c,
                                    int (*actor)(uint16_t *, void *), void *context,
                                    Ki2ProjectedFrameGuard *guard, int32_t prefix[3]) {
    if (!pixels || !s || !a || !c || !s->initialized) {
        return 0;
    }
    Ki2ProjectedGeometry *g = malloc(sizeof *g);
    if (!g) {
        return 0;
    }
    int result = ki2_projected_prepare(a, &s->camera, g);
    Ki2ProjectedFloorTable tables[3];
    int64_t carry = s->rotation;
    for (unsigned i = 0; result && i < 3; ++i) {
        if (i && a->settings[5 + i] == a->settings[4 + i]) {
            tables[i] = tables[i - 1];
            continue;
        }
        result = ki2_projected_floor_table(&tables[i], &s->camera, (int32_t)a->settings[5 + i],
                                           carry, &carry);
    }
    Draw draw = {s, a, c, actor, context};
    Ki2ProjectedCallbacks callbacks = {&draw, actors, objects};
    if (result) {
        result =
            ki2_projected_background(pixels, a, &s->camera, &s->backdrop) &&
            ki2_projected_mesh_memory(pixels, a, &s->camera, g, tables, &callbacks, guard, prefix);
    }
    free(g);
    return result;
}

int ki2_projected_scene_draw(uint16_t pixels[76800], const Ki2ProjectedScene *s,
                             const Ki2ProjectedAsset *a, const Ki2ProjectedConstants *c,
                             int (*actor)(uint16_t *, void *), void *context) {
    return ki2_projected_scene_draw_retained(pixels, s, a, c, actor, context, NULL);
}

int ki2_projected_scene_draw_retained(uint16_t pixels[76800], const Ki2ProjectedScene *s,
                                      const Ki2ProjectedAsset *a, const Ki2ProjectedConstants *c,
                                      int (*actor)(uint16_t *, void *), void *context,
                                      Ki2ProjectedFrameGuard *guard) {
    return ki2_projected_scene_draw_memory(pixels, s, a, c, actor, context, guard, NULL);
}
