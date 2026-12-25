/* The animated background state of the layered stages: view, moving objects
 * and clouds. */

#ifndef KI_LAYERED_SCENE_H
#define KI_LAYERED_SCENE_H
#include <stdint.h>
#include <assert.h>
#include <string.h>

/* State that lasts for the stage; the scene data itself stays in the assets. */
typedef struct {
    int origin_x, shake, sky_frame, sky_phase;
} KiLayeredView;

typedef struct {
    int x, y, velocity, width, height;
} KiLayeredObject;

typedef struct {
    int16_t x, y, countdown, phase, delay, velocity, scale;
} KiLayeredCloud;

typedef struct {
    unsigned initialized, sky_count, sky_cadence;
    KiLayeredView view;
    KiLayeredObject objects[4], draw_objects[4];
    KiLayeredCloud clouds[6], draw_clouds[6];
} KiLayeredScene;

static inline void ki_layered_objects_tick(KiLayeredObject *objects, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        int x = objects[i].x + objects[i].velocity;
        if (x >= 440) {
            x -= 560;
        }
        if (x < -120) {
            x += 560;
        }
        objects[i].x = x;
    }
}

static inline void ki_layered_clouds_tick(KiLayeredCloud *clouds, unsigned count,
                                          unsigned graphics_disable) {
    assert(graphics_disable <= 255);
    for (unsigned i = 0; i < count; ++i) {
        KiLayeredCloud *c = &clouds[i];
        if (!c->countdown) {
            int x = c->x - c->velocity;
            if (x < 0) {
                x += 1280;
            }
            c->x = x;
            int phase = c->phase + graphics_disable + 1;
            if (phase >= 48) {
                c->phase = 0;
                c->countdown = c->delay;
            } else {
                c->phase = phase;
                c->countdown = 1;
            }
        }
        --c->countdown;
    }
}

static inline void ki_layered_sky_tick(KiLayeredView *v, unsigned count, unsigned cadence,
                                       unsigned graphics_disable) {
    assert(graphics_disable <= 255 && cadence > 0 && count > 0);
    v->sky_phase += graphics_disable + 1;
    if (v->sky_phase >= (int)cadence) {
        v->sky_phase = 0;
    }
    if (!v->sky_phase && ++v->sky_frame >= (int)count) {
        v->sky_frame = 0;
    }
}

static inline void ki_layered_scene_boot(KiLayeredScene *s, const KiLayeredObject objects[4],
                                         const KiLayeredCloud clouds[6], unsigned count,
                                         unsigned cadence) {
    *s = (KiLayeredScene){.initialized = 1, .sky_count = count, .sky_cadence = cadence};
    memcpy(s->objects, objects, sizeof(s->objects));
    memcpy(s->draw_objects, objects, sizeof(s->draw_objects));
    memcpy(s->clouds, clouds, sizeof(s->clouds));
    memcpy(s->draw_clouds, clouds, sizeof(s->draw_clouds));
}

static inline void ki_layered_scene_tick_mode(KiLayeredScene *s, int origin_x, int shake,
                                              unsigned clouds) {
    assert(s->initialized);
    s->view.origin_x = origin_x;
    s->view.shake = shake;
    ki_layered_sky_tick(&s->view, s->sky_count, s->sky_cadence, 0);
    memcpy(s->draw_objects, s->objects, sizeof(s->objects));
    memcpy(s->draw_clouds, s->clouds, sizeof(s->clouds));
    ki_layered_objects_tick(s->objects, 4);
    if (clouds) {
        ki_layered_clouds_tick(s->clouds, 6, 0);
    }
}

static inline void ki_layered_scene_tick(KiLayeredScene *s, int origin_x, int shake) {
    ki_layered_scene_tick_mode(s, origin_x, shake, 1);
}
#endif
