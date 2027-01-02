/* Loads and draws desktop arenas. The flat-stage cache uses packed 18-bit
 * block references, flat-address motion, and BGR half blending from a
 * big-endian bank. */
#include "ki_platform.h"
#include "stage.h"
#include "runtime/practice.h"
#include "build/generated/ki2_stage_pack.h"
#include "runtime/fall_scene.h"
#include "runtime/layered_stage.h"
#include "runtime/projected_draw.h"
#include "platform/desktop/ki2/ki2_stage.h"
#include "platform/desktop/ki2/ki2_layered_stage.h"
#include "platform/desktop/ki2/ki2_launch_camera.h"
#include "platform/desktop/ki2/ki2_projected_scene.h"
#include "platform/desktop/ki2/ki2_projected_scene_codec.h"
#include "platform/desktop/ki2/ki2_scenery_particles.h"
#include "platform/desktop/ki2/ki2_scenery_entropy.h"
#include "platform/desktop/ki2/ki2_scenery_props.h"
#include "platform/desktop/ki2/ki2_scenery_weather.h"
#include "platform/desktop/ki2/ki2_scenery_debris.h"
#include "platform/desktop/ki2/ki2_scenery_contact.h"
#include "platform/desktop/ki2/ki2_museum_effects.h"
#include "platform/desktop/ki2/ki2_castle_effects.h"
#include "platform/desktop/ki2/ki2_spaceship_effects.h"
#include "core/render/projection.h"
#include "platform/desktop/ki2/ki2_screen_flash.h"
#include "platform/desktop/ki2/ki2_screen_weather.h"
#include "core/generated/hit_effects_data.h"
#include "core/effects/hit_effects_render.h"
#include "desktop_stages.h"
#include "platform/desktop/ki2/ki2_stages.h"
#include <stdlib.h>
#include <string.h>

enum { W = 320, H = 240, N = W * H };

static uint8_t *bank;
static unsigned bytes, key_offset, descriptor_offset, motion_offset;
static uint16_t *wide_views;
static uint16_t raw[N], half[N], warped[N];
static int last_frame = -1, last_scroll = -1;
static unsigned selected, frame_count, motion_count;
static Ki2StageAsset ki2_asset;
static Ki2StageState ki2_state;
static uint8_t ki2_frame[320 * 240 * 2];
static uint8_t ki2_unlayered_frame[320 * 240 * 2];
static uint32_t ki2_tick;
static KiSoundSink stage_sound;
static void *stage_sound_context;

void ki_stage_sound_sink(KiSoundSink sink, void *context) {
    stage_sound = sink;
    stage_sound_context = context;
}

static void ki2_prop_sound(void *context, unsigned selector) {
    const KiGame *g = context;
    if (stage_sound && selector) {
        KiSoundEvent e = {.tick = g->simulation.tick,
                          .source = 0x88005b68,
                          .value = (uint16_t)selector,
                          .direct = 1};
        stage_sound(stage_sound_context, &e);
    }
}

static unsigned ki2_mode;
static int ki2_ready;
static Ki2ProjectedAsset ki2_projected_asset;
static Ki2ProjectedConstants ki2_projected_constants;
static Ki2ProjectedScene ki2_projected_scene;
static int ki2_composed;
static Ki2ProjectedFrameGuard ki2_frame_guard[2];
static int32_t ki2_wall_prefix[3];
static uint32_t ki2_composed_tick;
static Ki2LayeredAsset ki2_bridge_asset;
static Ki2LayeredStage ki2_bridge;
static Ki2SceneryParticleAsset ki2_particle_asset;
static uint8_t *ki2_particle_bank;
static Ki2SceneryPropAsset ki2_prop_asset;
static Ki2SceneryProps ki2_props;
static uint8_t *ki2_prop_bank;
static uint8_t *ki2_weather_bank;
static Ki2SceneryWeatherAsset ki2_weather_asset;
static Ki2SceneryDebrisAsset ki2_debris_asset;
static uint8_t *ki2_debris_bank;

static int ki2_reaction_index(unsigned index) {
    return index == DESKTOP_STAGE_KI2_CASTLE || index == DESKTOP_STAGE_KI2_JUNGLE ||
           index == DESKTOP_STAGE_KI2_SPACESHIP || index == DESKTOP_STAGE_KI2_MUSEUM ||
           index == DESKTOP_STAGE_KI2_STONEHENGE || index == DESKTOP_STAGE_KI2_SHIP ||
           index == DESKTOP_STAGE_KI2_STREET;
}

static int ki2_weather_index(unsigned index) {
    return index == DESKTOP_STAGE_KI2_JUNGLE || index == DESKTOP_STAGE_KI2_SPACESHIP;
}

static int ki2_live_weather_index(unsigned index) {
    return ki2_weather_index(index) || index == DESKTOP_STAGE_KI2_STREET;
}

typedef struct {
    Ki2SceneryParticles particles;
    KiLayeredCamera camera;
    uint32_t random, entropy;
} Ki2CastleFire;

static Ki2CastleFire ki2_fire;
static uint32_t ki2_ship_phase;
static Ki2ScreenWeather ki2_screen_weather;
static uint16_t ki2_weather_clock;
static uint8_t ki2_ground_counter, ki2_ground_birth[25];

enum { KI2_GROUND_STATE_BYTES = 28 };

enum { KI2_SCREEN_WEATHER_STATE_BYTES = 2416 };

static int ki2_screen_weather_index(unsigned index) {
    return index == DESKTOP_STAGE_KI2_JUNGLE || index == DESKTOP_STAGE_KI2_SPACESHIP ||
           index == DESKTOP_STAGE_KI2_SHIP;
}

static size_t ki2_weather_owned_bytes(unsigned index) {
    return ki2_screen_weather_index(index)
               ? KI2_SCREEN_WEATHER_STATE_BYTES +
                     (index == DESKTOP_STAGE_KI2_JUNGLE ? KI2_GROUND_STATE_BYTES : 0)
               : 0;
}

static Ki2MuseumEffects ki2_museum;
static Ki2CastleEffects ki2_castle;
static Ki2SpaceshipEffects ki2_spaceship;
static uint8_t ki2_jungle_broken, ki2_stone_broken;

enum { KI2_JUNGLE_EFFECTS_BYTES = 4 };

static int ki2_visual_shake(const KiGame *g) {
    return selected == DESKTOP_STAGE_KI2_SPACESHIP && ki2_spaceship.draw_active
               ? ki2_spaceship.draw_shake
               : g->simulation.stage_shake;
}

static Ki2ReactionContact ki2_reaction_contact;

static void ki2_contact_input(const KiGame *g, Ki2ReactionContactInput in[2]) {
    for (unsigned i = 0; i < 2; ++i) {
        in[i] =
            (Ki2ReactionContactInput){g->combat.vitals[i].received_hits, g->combat.players[i].age,
                                      g->combat.players[i].reaction, g->combat.players[i].active,
                                      g->simulation.fighters[i].reaction_lock};
    }
}

static void ki2_contact_reset(const KiGame *g) {
    Ki2ReactionContactInput in[2];
    ki2_contact_input(g, in);
    ki2_reaction_contact_reset(&ki2_reaction_contact, in);
}

enum {
    KI2_FIRE_STATE_BYTES = 5600 + 52 + 8,
    KI2_PROP_STATE_BYTES = 10240 + 40 + 8,
    KI2_SHIP_STATE_BYTES = 52 + 4 + KI2_PROP_STATE_BYTES,
    KI2_AMBIENT_STATE_BYTES = 60 + KI2_PROP_STATE_BYTES
};

static int ki2_has_fire(void) {
    return selected == DESKTOP_STAGE_KI2_CASTLE;
}

static int ki2_has_particles(void) {
    return selected == DESKTOP_STAGE_KI2_CASTLE || selected == DESKTOP_STAGE_KI2_JUNGLE ||
           selected == DESKTOP_STAGE_KI2_STONEHENGE;
}

static int ki2_has_ship(void) {
    return selected == DESKTOP_STAGE_KI2_SHIP;
}

static int ki2_ambient_index(unsigned index) {
    return index == DESKTOP_STAGE_KI2_JUNGLE || index == DESKTOP_STAGE_KI2_SPACESHIP ||
           index == DESKTOP_STAGE_KI2_MUSEUM || index == DESKTOP_STAGE_KI2_STONEHENGE ||
           index == DESKTOP_STAGE_KI2_STREET;
}

static unsigned ki2_prop_slot(unsigned index) {
    static const uint8_t slot[8] = {KI2_STAGE_CASTLE, KI2_STAGE_JUNGLE, KI2_STAGE_SPACESHIP,
                                    KI2_STAGE_MUSEUM, KI2_STAGE_BRIDGE, KI2_STAGE_STONEHENGE,
                                    KI2_STAGE_SHIP,   KI2_STAGE_STREET};
    assert(index >= DESKTOP_STAGE_FIRST_KI2 && index < DESKTOP_STAGE_FIRST_KI2_PROJECTED);
    return slot[index - DESKTOP_STAGE_FIRST_KI2];
}

static unsigned ki2_prop_divisor(unsigned slot) {
    switch (slot) {
    case KI2_STAGE_CASTLE:
        return 230;
    case KI2_STAGE_JUNGLE:
        return 170;
    case KI2_STAGE_SPACESHIP:
    case KI2_STAGE_MUSEUM:
        return 270;
    case KI2_STAGE_STONEHENGE:
    case KI2_STAGE_STREET:
        return 260;
    case KI2_STAGE_SHIP:
        return 160;
    default:
        return 0;
    }
}

static int ki2_has_props(void) {
    return ki2_has_fire() || ki2_has_ship() || ki2_ambient_index(selected);
}

static size_t ki2_prop_owned_bytes(unsigned index) {
    return index == DESKTOP_STAGE_KI2_CASTLE ? KI2_FIRE_STATE_BYTES + KI2_PROP_STATE_BYTES
           : index == DESKTOP_STAGE_KI2_SHIP ? KI2_SHIP_STATE_BYTES
           : ki2_ambient_index(index)        ? KI2_AMBIENT_STATE_BYTES
                                             : 0;
}

static size_t ki2_live_prop_bytes(unsigned index) {
    return ki2_prop_owned_bytes(index) +
           (index == DESKTOP_STAGE_KI2_STONEHENGE ? 5600
            : ki2_reaction_index(index)           ? KI2_REACTION_CONTACT_BYTES
                                                  : 0) +
           (index == DESKTOP_STAGE_KI2_MUSEUM      ? KI2_MUSEUM_EFFECTS_BYTES
            : index == DESKTOP_STAGE_KI2_CASTLE    ? KI2_CASTLE_EFFECTS_BYTES
            : index == DESKTOP_STAGE_KI2_SPACESHIP ? KI2_SPACESHIP_EFFECTS_BYTES
            : index == DESKTOP_STAGE_KI2_JUNGLE    ? KI2_JUNGLE_EFFECTS_BYTES
                                                   : 0);
}

static size_t ki2_current_prop_bytes(unsigned index) {
    return ki2_live_prop_bytes(index) +
           (index == DESKTOP_STAGE_KI2_JUNGLE       ? sizeof(Ki2SceneryParticles)
            : index == DESKTOP_STAGE_KI2_STONEHENGE ? KI2_REACTION_CONTACT_BYTES + 4
                                                    : 0);
}

static int ki2_prop_body(const uint8_t *p) {
    return p[0] && p[0] != 0x24 && p[0] != 0x34;
}

/* Keep scenery entropy separate from KI1 combat. The source094e8 mixes CP0
 * Count; this deterministic host entropy input is an explicit adapter, not a
 * claim to reproduce the original whole-machine random population. */
static uint32_t ki2_fire_random(void *context) {
    Ki2CastleFire *s = context;
    /* Spaceship glows and Stonehenge growth/fireballs require decorrelation of the
     * provisional Count input. Other stage policies remain unchanged. */
    return ki2_scenery_random_next(&s->random, &s->entropy,
                                   selected == DESKTOP_STAGE_KI2_SPACESHIP ||
                                       selected == DESKTOP_STAGE_KI2_STONEHENGE);
}

static void ki2_fire_camera(Ki2CastleFire *s, const KiGame *g) {
    unsigned slot = ki2_prop_slot(selected);
    Ki2FlatCameraProfile profile;
    assert(ki2_scenery_flat_camera_profile(&ki2_prop_asset, slot, &profile));
    int32_t offset = profile.initial_x - 264 * 256;
    int initialized = s->camera.value[3] == 58368;
    int32_t x = initialized ? s->camera.value[0] : profile.initial_x;
    /* Legacy states without a camera cannot reconstruct its prior lag. Retain
     * an explicit translated host-camera approximation for that upgrade only. */
    if (!initialized && g->simulation.tick) {
        x = g->simulation.camera_x_q8 + offset;
    }
    if (selected == DESKTOP_STAGE_KI2_CASTLE) {
        profile.lower = ki2_castle.destruction.left_limit;
        profile.upper = ki2_castle.destruction.right_limit;
    }
    if (selected == DESKTOP_STAGE_KI2_MUSEUM) {
        profile.lower = ki2_museum.destruction.left_limit;
        profile.upper = ki2_museum.destruction.right_limit;
    }
    if (initialized && g->simulation.tick) {
        int32_t target, velocity;
        ki2_scenery_flat_camera_x(g->simulation.fighters[0].x_q8 + offset,
                                  g->simulation.fighters[1].x_q8 + offset, profile.lower,
                                  profile.upper, 0, &x, &target, &velocity);
    }
    if (!initialized) {
        if (x < 0) {
            x = 0;
        }
        if (x > (int32_t)profile.upper * 256) {
            x = (int32_t)profile.upper * 256;
        }
    }
    KiLayeredCamera c = {{x, slot == KI2_STAGE_STREET ? 218112 : 221184, 68608, 58368, 0, 3648, 0,
                          1966080, 524288, 524288, 0, 0, 0}};
    c.value[1] += ki2_visual_shake(g) * 256;
    s->camera = c;
}

/* Bind flat actors to the same fixed world translation as their source camera.
 * Reconstructing X from a KI1 screen pose lets its independent camera move an
 * idle actor through the scenery once either camera reaches a different limit. */
static int32_t ki2_flat_world_x(int32_t x) {
    Ki2FlatCameraProfile profile;
    assert(ki2_scenery_flat_camera_profile(&ki2_prop_asset, ki2_prop_slot(selected), &profile));
    return x + profile.initial_x - 264 * 256;
}

static void ki2_flat_project_camera(const KiLayeredCamera *camera, int32_t x, int32_t y, int32_t z,
                                    int32_t out[3]) {
    const float factor = 0.0000152000002344721f;
    float world[1][3] = {
        {(float)ki2_flat_world_x(x) * factor, (float)y * factor + 3.0f, (float)z * factor}};
    KiLayeredCamera c = *camera;
    c.value[11] -= 8 * 65536;
    ki_layered_project_count(&c, world, (int32_t (*)[3])out, 1);
}

void ki_stage_flat_project_point(void *context, int32_t x, int32_t y, int32_t z, int32_t out[3]) {
    (void)context;
    assert(ki2_has_props());
    ki2_flat_project_camera(&ki2_fire.camera, x, y, z, out);
}

static void prop_put(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (i * 8));
    }
}

/* Ship has only two breakable bodies and no native reuse of their slots.
 * Its source broken count is exactly derivable from intact/active/deleted
 * actor17/18 states already stored by v17, so no new save bytes are needed. */
static uint8_t ki2_ship_breaks(void) {
    unsigned count = 0;
    for (unsigned i = 17; i <= 18; ++i) {
        count += !ki2_props.actor[i][0] || ki2_props.actor[i][0xb4] != 0;
    }
    return (uint8_t)count;
}

static uint8_t ki2_street_breaks(void) {
    return (uint8_t)((ki2_props.actor[2][0] == 0x24) + ki2_props.actor[9][0xa0] +
                     ki2_props.actor[10][0xa0]);
}

static void ki2_prop_tick(const KiGame *g, const KiLayeredCamera *prior_camera) {
    uint8_t ship_breaks = selected == DESKTOP_STAGE_KI2_SHIP ? ki2_ship_breaks() : 0,
            street_breaks = selected == DESKTOP_STAGE_KI2_STREET ? ki2_street_breaks() : 0;
    uint8_t fighter[2][256] = {{0}};
    Ki2SceneryContact contact = {
        .fighter = {fighter[0], fighter[1]}, .sound = ki2_prop_sound, .sound_context = (void *)g};
    if (ki2_reaction_index(selected)) {
        Ki2ReactionContactInput in[2];
        ki2_contact_input(g, in);
        ki2_reaction_contact_step(&ki2_reaction_contact, in);
    }
    contact.ambient_only = ki2_ambient_index(selected);
    contact.collision_disabled = contact.ambient_only;
    contact.random = ki2_fire_random;
    contact.random_context = &ki2_fire;
    contact.weather = ki2_live_weather_index(selected) ? &ki2_weather_asset : NULL;
    contact.frame = ki2_screen_weather_index(selected) ? ki2_weather_clock : g->simulation.tick;
    contact.secondary_glows = selected == DESKTOP_STAGE_KI2_SPACESHIP;
    contact.rate = 0xc800c8;
    if (selected == DESKTOP_STAGE_KI2_SHIP) {
        contact.break_count = &ship_breaks;
    }
    if (selected == DESKTOP_STAGE_KI2_JUNGLE) {
        contact.hanging_effects = 1;
        contact.particles = &ki2_fire.particles;
        contact.break_count = &ki2_jungle_broken;
        contact.debris = &ki2_debris_asset;
        contact.collision_disabled = 0;
    }
    if (selected == DESKTOP_STAGE_KI2_SPACESHIP) {
        contact.spaceship = &ki2_spaceship.impact;
        contact.collision_disabled = 0;
    }
    if (selected == DESKTOP_STAGE_KI2_CASTLE) {
        contact.destruction = &ki2_castle.destruction;
        contact.debris = &ki2_debris_asset;
    }
    if (selected == DESKTOP_STAGE_KI2_MUSEUM) {
        contact.destruction = &ki2_museum.destruction;
        contact.debris = &ki2_debris_asset;
        contact.collision_disabled = 0;
    }
    if (selected == DESKTOP_STAGE_KI2_STONEHENGE) {
        contact.stone_bodies = 1;
        contact.break_count = &ki2_stone_broken;
        contact.collision_disabled = 0;
        contact.stone_fire = 1;
        contact.debris = &ki2_debris_asset;
        contact.particles = &ki2_fire.particles;
    }
    if (selected == DESKTOP_STAGE_KI2_STREET) {
        contact.street_signs = 1;
        contact.break_count = &street_breaks;
        contact.street_bodies = 1;
        contact.street_emitter = 1;
        contact.debris = &ki2_debris_asset;
    }
    for (unsigned i = 0; i < 2; ++i) {
        const KiFighter *f = &g->simulation.fighters[i];
        prop_put(fighter[i] + 4, (uint32_t)ki2_flat_world_x(f->x_q8));
        prop_put(fighter[i] + 12, (uint32_t)f->elevation_q8);
        /* Original034a8 updates fighters and then scenery before01e58..020cc
         * publishes this tick's projection. Screen-space scenery contact uses
         * the preceding published X, just as the prop's retained068 does.
         * World-space contact below still uses the current host pose. */
        const KiFighter *published = g->simulation.tick ? &g->simulation.prior_fighters[i] : f;
        int32_t point[3] = {published->screen_x_q16, published->screen_y_q16, 0};
        ki2_flat_project_camera(prior_camera, published->x_q8, published->elevation_q8,
                                68608 + published->depth_q8, point);
        prop_put(fighter[i] + 16, (uint32_t)f->velocity_y_q8);
        prop_put(fighter[i] + 0x68,
                 (uint32_t)point[0] + (uint32_t)(published->jitter_offset * 65536));
        prop_put(fighter[i] + 0x98, (uint32_t)f->elevation_q8);
        fighter[i][0x24] = (uint8_t)(f->facing > 0 ? 2 : -2);
        /* Ordinary native hit publication enables the source body-contact box.
         * KI2-specific attack-class mappings remain a separate host audit. */
        contact.attack_life[i] = (uint8_t)(g->combat.players[i].hit_life != 0);
        if (ki2_reaction_index(selected)) {
            contact.attack_class[i] = ki2_reaction_contact.value[i];
        }
        if (selected == DESKTOP_STAGE_KI2_MUSEUM || selected == DESKTOP_STAGE_KI2_CASTLE ||
            selected == DESKTOP_STAGE_KI2_JUNGLE || selected == DESKTOP_STAGE_KI2_SHIP ||
            selected == DESKTOP_STAGE_KI2_STREET || selected == DESKTOP_STAGE_KI2_STONEHENGE) {
            /* World contact and rendering share the fixed translation.
             * Jitter from source 02018 applies only to screen X. */
            fighter[i][0x84] = (uint8_t)f->impact_speed_q8;
            fighter[i][0x85] = (uint8_t)((uint32_t)f->impact_speed_q8 >> 8);
        }
    }
    for (unsigned i = 2; i < 40; ++i) {
        if (!ki2_prop_body(ki2_props.actor[i]) &&
            !(contact.weather && ki2_props.actor[i][0] == 0x24)) {
            continue;
        }
        Ki2SceneryContact actor_contact = contact;
        if (selected == DESKTOP_STAGE_KI2_STREET &&
            (ki2_props.actor[i][0] == 0x2c || ki2_props.actor[i][0] == 0x2b || i == 2 || i == 9 ||
             i == 10)) {
            actor_contact.collision_disabled = 0;
        }
        /* Original034a8 still dispatches scenery during fighter6ffc hit stop;
         * each prop keeps its own pause/sequence/contact rules. */
        {
            int ok = ki2_scenery_prop_step(&ki2_props, &ki2_prop_asset, i, &actor_contact);
            if (!ok) {
                fprintf(stderr,
                        "KI2_PROP_REJECT stage=%u tick=%u index=%u type=%u pc=%02x%02x%02x%02x\n",
                        selected, g->simulation.tick, i, ki2_props.actor[i][0],
                        ki2_props.actor[i][0x23], ki2_props.actor[i][0x22],
                        ki2_props.actor[i][0x21], ki2_props.actor[i][0x20]);
            }
            if (!ok) {
                unsigned active = 0;
                for (unsigned j = 2; j < 40; ++j) {
                    active += ki2_props.actor[j][0] != 0;
                }
                fprintf(stderr, "KI2_PROP_REJECT active=%u rate=%u e0=%u e7=%u f8=%u\n", active,
                        ki2_props.actor[i][0x42] | ki2_props.actor[i][0x43] << 8,
                        ki2_props.actor[i][0xe0], ki2_props.actor[i][0xe7],
                        ki2_props.actor[i][0xf8]);
            }
            assert(ok);
        }
    }
    if (selected == DESKTOP_STAGE_KI2_SHIP) {
        assert(ship_breaks == ki2_ship_breaks());
    }
    if (selected == DESKTOP_STAGE_KI2_STREET) {
        assert(street_breaks == ki2_street_breaks());
    }
}

static int ki2_prop_draw(uint16_t *pixels, unsigned front) {
    unsigned first = 40;
    for (unsigned rank = 0; rank < 40; ++rank) {
        if (ki2_props.order[rank] < 2 && rank < first) {
            first = rank;
        }
    }
    for (unsigned rank = 40; rank-- > 0;) {
        unsigned i = ki2_props.order[rank];
        if (i < 2 || !ki2_prop_body(ki2_props.actor[i])) {
            continue;
        }
        if ((rank < first) != !!front) {
            continue;
        }
        if (!ki2_scenery_prop_draw(pixels, ki2_props.actor[i], &ki2_asset, &ki2_prop_asset,
                                   &ki2_particle_asset)) {
            fprintf(stderr, "KI2_PROP_DRAW_REJECT index=%u type=%u style=%u group=%u scale=%u\n", i,
                    ki2_props.actor[i][0], ki2_props.actor[i][0x94],
                    (unsigned)(ki2_props.actor[i][0x34] | ki2_props.actor[i][0x35] << 8),
                    (unsigned)(ki2_props.actor[i][0x70] | ki2_props.actor[i][0x71] << 8 |
                               ki2_props.actor[i][0x72] << 16 |
                               (uint32_t)ki2_props.actor[i][0x73] << 24));
            return 0;
        }
    }
    return 1;
}

static int ki2_street_reflections(uint16_t *pixels) {
    for (unsigned i = 40; i-- > 2;) {
        if (!ki2_scenery_street_reflection(pixels, ki2_props.actor[i], &ki2_asset, &ki2_prop_asset,
                                           &ki2_particle_asset)) {
            const uint8_t *p = ki2_props.actor[i];
            fprintf(stderr,
                    "KI2_STREET_REFLECTION rejected tick=%u actor=%u type=%u group=%u frame=%u "
                    "palette=%u scale=%u xscale=%u yscale=%u\n",
                    ki2_tick, i, p[0], p[0x34] | p[0x35] << 8, p[0x14], p[0x8c],
                    p[0x70] | p[0x71] << 8, p[0x58] | p[0x59] << 8, p[0x5a] | p[0x5b] << 8);
            return 0;
        }
    }
    return 1;
}

static int ki2_fire_draw(uint16_t *pixels, const KiGame *g, unsigned front) {
    uint64_t threshold = ((uint64_t)g->simulation.fighters[0].projection_scale +
                          g->simulation.fighters[1].projection_scale) *
                         256;
    if (!threshold) {
        threshold = 2097152;
    }
    for (unsigned i = 0; i < KI2_SCENERY_PARTICLES; ++i) {
        const uint8_t *p = ki2_fire.particles.value[i];
        if (!p[0] || (selected == DESKTOP_STAGE_KI2_JUNGLE &&
                      (ki2_ground_birth[i >> 3] & (1u << (i & 7))))) {
            continue;
        }
        int32_t point[3];
        ki2_scenery_particle_project(p, &ki2_fire.camera, point);
        if ((point[2] >= (int64_t)threshold) != !!front) {
            continue;
        }
        unsigned type = p[0] & 127;
        if (selected == DESKTOP_STAGE_KI2_JUNGLE && (type == 10 || type == 11)) {
            unsigned color = p[3] & 127;
            uint16_t palette[128];
            if (!(ki2_prop_asset.palette_mask[color >> 3] & (1u << (color & 7)))) {
                return 0;
            }
            for (unsigned j = 0; j < 128; ++j) {
                palette[j] = (uint16_t)(ki2_prop_asset.palettes[color * 256 + j * 2] |
                                        ki2_prop_asset.palettes[color * 256 + j * 2 + 1] << 8);
            }
            if (!ki2_scenery_stage_particle_draw(pixels, p, point, &ki2_asset, palette)) {
                return 0;
            }
        } else if (!ki2_scenery_particle_draw(pixels, p, point, &ki2_asset, &ki2_particle_asset,
                                              0)) {
            return 0;
        }
    }
    return 1;
}

static int ki2_has_bridge(void) {
    return selected == DESKTOP_STAGE_KI2_BRIDGE;
}

int ki_stage_is_ki2_bridge(void) {
    return ki2_has_bridge();
}

/* Original camera inputs in a shared planar host frame. KI1 movement stays
 * unchanged; relative positions feed the source camera, springs and actors. */
static int32_t ki2_bridge_ground(int32_t x, unsigned rest) {
    if (!rest) {
        return ki2_layered_ground(ki2_bridge.actor_ground, x, 0);
    }
    float heights[50];
    for (unsigned i = 0; i < 50; ++i) {
        heights[i] = ki2_bridge.mesh.node[i][11];
    }
    return ki2_layered_ground(heights, x, 0);
}

static Ki2LaunchCamera ki2_launch;

static unsigned ki2_high_ultra(const KiGame *g) {
    return g->combat.announcer.ultra_mode &&
           (g->simulation.fighters[0].shadow_height_q8 > 256 * 256 ||
            g->simulation.fighters[1].shadow_height_q8 > 256 * 256);
}

/* Cinder source coordinates, with only hit-launch elevations enabled. The
 * two reference rigs share shake/yaw/positions; only their height differs. */
static void ki2_launch_tick(const KiGame *g) {
    KiProjectedMotionInput in = {.distance = g->simulation.separation_distance_q8,
                                 .shake = g->simulation.stage_shake,
                                 .ground_height = 917504,
                                 .origin_height = 14.0f,
                                 .origin_limit = 40.0f};
    if (!ki2_launch.initialized) {
        ki2_launch_camera_reset(&ki2_launch);
    }
    if (g->combat.announcer.ultra_mode) {
        ki2_launch.raised = ki2_launch.ground;
    }
    for (unsigned p = 0; p < 2; ++p) {
        const KiFighter *f = &g->simulation.fighters[p];
        in.actor[p][0] = -(float)(f->x_q8 - 264 * 256) * 0.0000152f;
        in.actor[p][1] = 14.0f;
        if (!g->combat.announcer.ultra_mode && f->airborne && f->reaction_lock) {
            in.actor[p][1] += (float)f->shadow_height_q8 * 0.0000152f;
        }
        in.actor[p][2] = -(float)f->depth_q8 * 0.0000152f;
    }
    assert(ki2_launch_camera_tick(&ki2_launch, &in));
}

static KiLayeredCameraInput ki2_bridge_input(const KiGame *g) {
    KiLayeredCameraInput in = {.zoom_hold = 1, .shake = g->simulation.stage_shake};
    for (unsigned p = 0; p < 2; ++p) {
        const KiFighter *f = &g->simulation.fighters[p];
        in.x[p] = ki2_layered_host_x(f->x_q8, g->simulation.camera_x_q8);
        in.z[p] = 68608 + f->depth_q8;
        in.air[p] = f->shadow_height_q8;
        in.velocity_y[p] = f->velocity_y_q8;
        int32_t ground = ki2_bridge_ground(in.x[p], 1);
        in.ground[p] = f->ground_q8 + ground - (ground >> 2);
    }
    return in;
}

static KiLayeredAsset layered_asset;
static KiLayeredInitial layered_initial;
static uint16_t layered_pixels[N];
static KiProjectedAsset projected_asset;
static KiFallAsset fall_asset;
static uint8_t *fall_bank;
static KiProjectedDrawAsset projected_draw;
static KiProjectedScene projected_initial;
static uint16_t projected_palette[20][16], projected_palette8[20][64];
static const unsigned palette8_sizes[20] = {64, 16, 16, 16, 16, 16, 16, 64, 16, 16,
                                            16, 16, 16, 16, 16, 16, 16, 16, 16, 16};
static KiProjectedScene8 projected_initial8;
static KiProjectedScene7 projected_initial7;
static KiProjectedScene6 projected_initial6;
static KiProjectedScreen6Asset projected_screen6;
static KiProjectedWorld8Asset projected_world6;
static KiProjectedScreen7Asset projected_screen7;
static KiProjectedSpriteAsset projected_sprites7[4];
static uint16_t projected_palette7[21][64];
static KiProjectedPalette7 projected_palette7_memory;
static const unsigned palette7_sizes[21] = {64, 16, 16, 16, 16, 16, 16, 64, 16, 16, 64,
                                            16, 16, 16, 16, 16, 16, 64, 16, 16, 32};
static KiProjectedMaterials projected_materials;
static KiProjectedScreen8Asset projected_screen8;
static KiProjectedWorld8Asset projected_world8;

static const struct {
    const char *path, *name, *label, *key;
    unsigned divisor;
    uint8_t music[4];
    unsigned frames, maps, wrap, guard_last_view;
} stages[] = {
    {"/glacius/cache.bin", "Glacius", "Glacius", "glacius", 280, {1, 2, 2, 3}, 100, 99, 0, 0},
    {"/castle/cache.bin",
     "Castle (stage 1)",
     "Castle",
     "castle",
     220,
     {39, 40, 40, 43},
     100,
     99,
     0,
     0},
    {"/gym/cache.bin", "Gym (stage 0)", "Gym", "gym", 380, {10, 11, 11, 12}, 100, 99, 0, 0},
    {"/temple/cache.bin",
     "Temple (stage 10)",
     "Temple",
     "temple",
     220,
     {30, 31, 31, 32},
     100,
     99,
     0,
     0},
    {"/statue/cache.bin",
     "Statue (stage 11)",
     "Statue",
     "statue",
     400,
     {30, 31, 31, 32},
     100,
     99,
     0,
     0},
    {"/factory/cache.bin",
     "Factory (stage 12)",
     "Factory",
     "factory",
     160,
     {18, 19, 19, 29},
     100,
     99,
     0,
     0},
    {"/lava/cache.bin", "Lava (stage 14)", "Lava", "lava", 230, {24, 25, 25, 26}, 100, 99, 0, 0},
    {"/catwalk/cache.bin",
     "Catwalk (stage 15)",
     "Catwalk",
     "catwalk",
     310,
     {70, 71, 71, 73},
     100,
     99,
     0,
     0},
    {"/ruins/cache.bin", "Ruins (stage 4)", "Ruins", "ruins", 360, {39, 40, 40, 43}, 91, 89, 0, 0},
    {"/skull/cache.bin", "Skull (stage 13)", "Skull", "skull", 350, {24, 25, 25, 26}, 20, 20, 1, 0},
    {"/street/cache.bin",
     "Street (stage 2)",
     "Street",
     "street",
     240,
     {15, 16, 16, 17},
     100,
     100,
     0,
     1},
    {"/reactor/cache.bin",
     "Reactor (stage 20)",
     "Reactor",
     "reactor",
     0,
     {20, 21, 21, 23},
     0,
     0,
     0,
     0},
    {"/canyon/cache.bin", "Canyon (stage 5)", "Canyon", "canyon", 0, {36, 37, 37, 38}, 0, 0, 0, 0},
    {"/stage9/cache.bin",
     "Sky arena (stage 9)",
     "Sky arena",
     "stage9",
     0,
     {44, 45, 45, 47},
     0,
     0,
     0,
     0},
    {"/stage8/cache.bin",
     "Sunset arena (stage 8)",
     "Sunset arena",
     "stage8",
     0,
     {20, 21, 21, 23},
     0,
     0,
     0,
     0},
    {"/stage7/cache.bin",
     "Moonlit roof (stage 7)",
     "Moonlit roof",
     "stage7",
     0,
     {44, 45, 45, 47},
     0,
     0,
     0,
     0},
    {"/stage6/cache.bin",
     "Storm arena (stage 6)",
     "Storm arena",
     "stage6",
     0,
     {66, 67, 67, 69},
     0,
     0,
     0,
     0},

#define KI2_STAGE_ENTRY(path, label, name, key)                                                    \
    {path, label, name, key, 0, {1, 2, 2, 3}, 0, 0, 0, 0},
    KI2_STAGE_PACK_CATALOG(KI2_STAGE_ENTRY)
#undef KI2_STAGE_ENTRY
}; /* Original E22C loader, E424 camera divisor and E4D4 music quartets. */

/* Every stage, or only the KI1 stages when the KI2 pack is not installed. */
static unsigned stage_total = sizeof(stages) / sizeof(*stages);

void ki_stage_find_packs(void) {
    stage_total = ki_asset_exists(stages[DESKTOP_STAGE_FIRST_KI2].path)
                      ? sizeof(stages) / sizeof(*stages)
                      : DESKTOP_STAGE_FIRST_KI2;
}

unsigned ki_stage_count(void) {
    return stage_total;
}

/* The simulation sees every KI2 stage as Mountain Temple. */
static const unsigned original_ids[] = {
#define KI1_ORIGINAL(name) KI1_STAGE_##name,
#define KI2_ORIGINAL(name) KI1_STAGE_MOUNTAIN_TEMPLE,
    DESKTOP_KI1_STAGES(KI1_ORIGINAL) DESKTOP_KI2_STAGES(KI2_ORIGINAL)
#undef KI2_ORIGINAL
#undef KI1_ORIGINAL
};

int ki_stage_is_ki2(void) {
    return selected >= DESKTOP_STAGE_FIRST_KI2;
}

int ki_stage_is_ki2_projected(void) {
    return selected >= DESKTOP_STAGE_FIRST_KI2_PROJECTED;
}

_Static_assert(sizeof(original_ids) / sizeof(*original_ids) == sizeof(stages) / sizeof(*stages) &&
                   sizeof(stages) / sizeof(*stages) == DESKTOP_STAGE_COUNT,
               "Stage identity catalog");

int ki_stage_index_original(unsigned original) {
    for (unsigned i = 0; i < ki_stage_count(); ++i) {
        if (original_ids[i] == original) {
            return (int)i;
        }
    }
    return -1;
}

unsigned ki_stage_original(void) {
    return original_ids[selected];
}

const KiLayeredAsset *ki_stage_layered_asset(unsigned original) {
    if (!bank || !ki_stage_is_layered() || ki_stage_is_ki2() ||
        original != ki_stage_original() || original != layered_initial.original_stage) {
        return NULL;
    }
    return &layered_asset;
}

const uint8_t *ki_stage_motion_maps(unsigned original, unsigned *count) {
    if (!bank || ki_stage_is_ki2() || original != ki_stage_original() ||
        !stages[selected].maps || motion_count != stages[selected].maps ||
        motion_offset > bytes || motion_count > (bytes - motion_offset) / 1200) {
        *count = 0;
        return NULL;
    }
    *count = motion_count;
    return bank + motion_offset;
}

const char *ki_stage_name_at(unsigned stage) {
    assert(stage < ki_stage_count());
    return stages[stage].name;
}

const char *ki_stage_label_at(unsigned stage) {
    static const struct {
        const char *key, *label;
    } ki2_labels[] = {

#define KI2_STAGE_LABEL(name, code, id, label) {"ki2-" #id, label},
        KI2_STAGES(KI2_STAGE_LABEL)
#undef KI2_STAGE_LABEL
    };

    assert(stage < ki_stage_count());
    if (stage < DESKTOP_STAGE_FIRST_KI2) {
        return ki_practice_stage_label(original_ids[stage]);
    }
    for (unsigned i = 0; i < sizeof ki2_labels / sizeof *ki2_labels; ++i) {
        if (!strcmp(stages[stage].key, ki2_labels[i].key)) {
            return ki2_labels[i].label;
        }
    }
    assert(0 && "Missing KI2 stage label");
    return stages[stage].label;
}

int ki_stage_index(const char *key) {
    for (unsigned i = 0; i < ki_stage_count(); ++i) {
        if (!strcmp(stages[i].key, key)) {
            return (int)i;
        }
    }
    return -1;
}

unsigned ki_stage_selected(void) {
    return selected;
}

const char *ki_stage_name(void) {
    return stages[selected].name;
}

const char *ki_stage_key(void) {
    return stages[selected].key;
}

const uint8_t *ki_stage_music(void) {
    return stages[selected].music;
}

int ki_stage_is_coliseum(void) {
    return !strcmp(stages[selected].key, "reactor");
}

int ki_stage_is_canyon(void) {
    return !strcmp(stages[selected].key, "canyon");
}

int ki_stage_is_layered(void) {
    return ki_stage_is_coliseum() || ki_stage_is_canyon();
}

static int is_castle_rooftop(void) {
    return !strcmp(stages[selected].key, "stage6");
}

static int is_chicago_rooftop(void) {
    return !strcmp(stages[selected].key, "stage7");
}

static int is_desert_rooftop(void) {
    return !strcmp(stages[selected].key, "stage8");
}

int ki_stage_is_projected(void) {
    return is_castle_rooftop() || is_chicago_rooftop() || is_desert_rooftop() ||
           !strcmp(stages[selected].key, "stage9");
}

/* Clears the KI2 stage's frame, weather, props and projected scene for a new bout. */
static void ki2_stage_reset_state(KiGame *g) {
    ki2_stage_state_init(&ki2_state, ki2_mode);
    memset(&ki2_launch, 0, sizeof ki2_launch);
    memset(ki2_frame, 0, sizeof ki2_frame);
    ki2_ready = 0;
    memset(&ki2_screen_weather, 0, sizeof ki2_screen_weather);
    ki2_weather_clock = 0;
    ki2_ground_counter = 0;
    memset(ki2_ground_birth, 0, sizeof ki2_ground_birth);
    if (ki2_has_bridge()) {
        /*00418 clears mesh/clock ownership before15b38 initializes the rig. */
        KiLayeredCamera prior = ki2_bridge.camera;
        memset(&ki2_bridge, 0, sizeof ki2_bridge);
        ki2_bridge.camera = prior;
        ki_layered_camera_reset_state(&ki2_bridge.camera);
        ki2_layered_stage_reset(&ki2_bridge);
    }
    if (ki2_has_props()) {
        ki2_contact_reset(g);
        if (selected == DESKTOP_STAGE_KI2_MUSEUM) {
            ki2_museum_effects_reset(&ki2_museum);
        }
        if (selected == DESKTOP_STAGE_KI2_CASTLE) {
            ki2_castle_effects_reset(&ki2_castle);
        }
        if (selected == DESKTOP_STAGE_KI2_SPACESHIP) {
            memset(&ki2_spaceship, 0, sizeof ki2_spaceship);
        }
        if (selected == DESKTOP_STAGE_KI2_JUNGLE) {
            ki2_jungle_broken = 0;
        }
        if (selected == DESKTOP_STAGE_KI2_STONEHENGE) {
            ki2_stone_broken = 0;
        }
        memset(&ki2_fire, 0, sizeof ki2_fire);
        ki2_fire.random = g->effects.rng ? g->effects.rng : 0x31415926;
        assert(ki2_scenery_props_reset(&ki2_props, &ki2_prop_asset, ki2_prop_slot(selected)));
    }
    if (ki_stage_is_ki2_projected()) {
        if (!ki2_projected_scene.initialized && !ki2_projected_scene.objects.random) {
            ki2_projected_scene.objects.random = g->effects.rng ? g->effects.rng : 0x31415926u;
        }
        ki2_projected_scene_reset(&ki2_projected_scene, &ki2_projected_asset,
                                  &ki2_projected_constants);
        ki2_composed = 0;
    }
}

/* Boots or rebinds the layered scene's sky and aligns its view with the stage. */
static void layered_scene_reset(KiGame *g) {
    if (!g->layered_scene.initialized) {
        ki_layered_scene_boot(&g->layered_scene, layered_initial.objects, layered_initial.clouds,
                              layered_asset.fields[9], layered_asset.fields[10]);
    }
    if (g->layered_scene.sky_count != (unsigned)layered_asset.fields[9] ||
        g->layered_scene.sky_cadence != (unsigned)layered_asset.fields[10]) {
        /* Provisional MVP stage-switch guard. Original shared sky lifetime
         * across mode changes has not been accepted; keep objects/clouds
         * and valid same-mode phase intact while rebinding this bundle. */
        g->layered_scene.sky_count = layered_asset.fields[9];
        g->layered_scene.sky_cadence = layered_asset.fields[10];
        g->layered_scene.view.sky_frame %= g->layered_scene.sky_count;
        g->layered_scene.view.sky_phase %= g->layered_scene.sky_cadence;
        fprintf(stderr, "STAGE_SKY provisional_mode_switch=1 count=%u cadence=%u\n",
                g->layered_scene.sky_count, g->layered_scene.sky_cadence);
    }
    g->layered_scene.view.origin_x = g->simulation.stage_points[0][0] >> 16;
    g->layered_scene.view.shake = g->simulation.stage_shake;
}

static void stage_tick(const KiGame *g, bool snap_camera);

void ki_stage_reset_scene(KiGame *g, unsigned p1, unsigned p2, unsigned cpu_mask,
                          const uint8_t *effect_bank, bool snap_camera) {
    KiLayeredScene persistent = g->layered_scene;
    KiCanyonScene geometry = g->canyon_scene;
    KiProjectedMotion motion = g->simulation.projected_motion;
    KiProjectedScene9 scene = g->projected_scene;
    KiProjectedScene8 scene8 = g->projected_scene8;
    KiProjectedScene7 scene7 = g->projected_scene7;
    KiProjectedScene6 scene6 = g->projected_scene6;
    KiProjectedFlash flash = g->projected_flash;
    bool ok = is_castle_rooftop()
                  ? ki_game_reset_castle_rooftop_players_from(g, p1, p2, cpu_mask, &motion)
              : is_chicago_rooftop()
                  ? ki_game_reset_chicago_rooftop_players_from(g, p1, p2, cpu_mask, &motion)
              : is_desert_rooftop()
                  ? ki_game_reset_desert_rooftop_players_from(g, p1, p2, cpu_mask, &motion)
              : ki_stage_is_projected()
                  ? ki_game_reset_sky_platform_players_from(g, p1, p2, cpu_mask, &motion)
              : ki_stage_is_canyon()   ? ki_game_reset_canyon_players(g, p1, p2, cpu_mask)
              : ki_stage_is_coliseum() ? ki_game_reset_coliseum_players(g, p1, p2, cpu_mask)
                                       : ki_game_reset_players(g, p1, p2, cpu_mask);
    assert(ok);
    if (ki_stage_is_ki2()) {
        ki2_stage_reset_state(g);
    }
    /* Flat arenas share projection, but E450 camera limits and world helpers
     * use the actual original arena ID. Stage 0 is Boxing Gym; default Mountain Temple is 3. */
    if (!ki_stage_is_layered() && !ki_stage_is_projected()) {
        g->simulation.stage = ki_stage_original();
    }
    g->layered_scene = persistent;
    g->canyon_scene = geometry;
    g->projected_scene7 = scene7;
    g->projected_scene8 = scene8;
    g->projected_scene = scene;
    g->projected_scene6 = scene6;
    g->projected_flash = flash;
    if (is_castle_rooftop()) {
        assert(ki_game_castle_rooftop_scene_init(g, &projected_initial6));
    } else if (is_chicago_rooftop()) {
        assert(ki_game_chicago_rooftop_scene_init(g, &projected_initial7));
    } else if (is_desert_rooftop()) {
        assert(ki_game_desert_rooftop_scene_init(g, &projected_initial8));
    } else if (ki_stage_is_projected()) {
        assert(ki_game_sky_platform_scene_init(g, projected_initial.world,
                                               projected_initial.projected));
    } else {
        g->simulation.projected_motion = motion;
        g->projected_scene = scene;
    }
    if (ki_stage_is_canyon()) {
        assert(effect_bank);
        bool initialized = ki_game_canyon_scene_init(g, effect_bank, KI_FX_BYTES);
        assert(initialized);
    }
    if (ki_stage_is_layered()) {
        layered_scene_reset(g);
    }
    if (snap_camera && (ki_stage_is_layered() || ki_stage_is_projected())) {
        ki_game_snap_camera(g);
    }
    if (ki_stage_is_ki2()) {
        stage_tick(g, snap_camera);
        ki_stage_bind_physics(g);
    }
}

void ki_stage_reset(KiGame *g, unsigned p1, unsigned p2, unsigned cpu_mask,
                    const uint8_t *effect_bank) {
    ki_stage_reset_scene(g, p1, p2, cpu_mask, effect_bank, false);
}

int ki_stage_restore(const KiGame *g) {
    int restored = ki_stage_index_original(g->simulation.stage);
    if (restored < 0) {
        return 0;
    }
    ki_stage_select((unsigned)restored);
    if (is_castle_rooftop()) {
        return ki_projected_scene6_valid(&g->projected_scene6, 1) &&
               ki_projected_flash_valid(&g->projected_flash) &&
               !memcmp(g->projected_scene6.world, projected_initial6.world,
                       KI_CASTLE_ROOFTOP_STATIC_POINTS * 3 * sizeof(float));
    }
    if (is_chicago_rooftop()) {
        return ki_projected_scene7_valid(&g->projected_scene7, 1) &&
               !memcmp(g->projected_scene7.world, projected_initial7.world,
                       sizeof g->projected_scene7.world);
    }
    if (is_desert_rooftop()) {
        return ki_projected_scene8_valid(&g->projected_scene8, 1) &&
               !memcmp(g->projected_scene8.world, projected_initial8.world,
                       sizeof(float) * KI_DESERT_ROOFTOP_STATIC_POINTS * 3);
    }
    if (ki_stage_is_projected()) {
        return g->projected_scene.initialized &&
               !memcmp(g->projected_scene.world, projected_initial.world,
                       sizeof g->projected_scene.world);
    }
    return !ki_stage_is_layered() ||
           ((!ki_stage_is_canyon() || g->canyon_scene.initialized) &&
            g->layered_scene.initialized &&
            g->layered_scene.sky_count == (unsigned)layered_asset.fields[9] &&
            g->layered_scene.sky_cadence == (unsigned)layered_asset.fields[10]);
}

/* Original 88030b04 inclusive clamp; stage13 88030b20 unsigned modulo. */
static unsigned normalized(unsigned scroll) {
    unsigned limit = stages[selected].maps * 8;
    if (stages[selected].wrap) {
        return scroll % limit;
    }
    /* Chicago Alley original inclusive800 is an invalid descriptor. Its natural fresh
     * zero-skew camera reaches only799. Native shared Mountain Temple camera can exceed
     * this domain: defensively hold799 until stage-specific camera fidelity is
     * implemented. Provisional MVP guard, not the original renderer clamp. */
    if (stages[selected].guard_last_view) {
        --limit;
    }
    return scroll > limit ? limit : scroll;
}

unsigned ki_stage_scroll(int x) {
    if (ki_stage_is_layered() || ki_stage_is_projected()) {
        return 0;
    }
    /* KI2 backgrounds span the existing KI1 combat camera range. This is an
     * explicit content mapping; KI2 combat/physics are not being imported. */
    if (ki_stage_is_ki2()) {
        if (ki_stage_is_ki2_projected()) {
            return 0;
        }
        if (ki2_has_bridge()) {
            /* The bitmap backdrop has a finite original scroll range even
             * while the new Ultra view follows a fighter beyond its rig limit. */
            int32_t limit =
                120000 - (int64_t)120000 *
                             ki2_launch_camera_distance(&ki2_launch, ki2_bridge.camera.value[3]) /
                             180224;
            int32_t anchor = ki_layered_bounded(ki2_bridge.camera.value[0], -limit, limit);
            return (unsigned)(anchor + 81152) / 420;
        }
        if (ki2_has_props()) {
            int scroll = ki2_fire.camera.value[0] / (int)ki2_prop_divisor(ki2_prop_slot(selected));
            return scroll < 0 ? 0 : scroll > 784 ? 784 : (unsigned)scroll;
        }
        if (x < 0) {
            x = 0;
        }
        uint64_t scroll = (uint64_t)(unsigned)x * 784 / (870 * 256);
        return scroll > 784 ? 784 : (unsigned)scroll;
    }
    int scroll = x / (int)stages[selected].divisor;
    return stages[selected].wrap ? normalized((unsigned)scroll)
           : scroll < 0          ? 0
                                 : normalized((unsigned)scroll);
}

static unsigned be32(const uint8_t *p) {
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

static unsigned be16(const uint8_t *p) {
    return (unsigned)p[0] << 8 | p[1];
}

static void ki2_world(int32_t x, int32_t y, int32_t z, float world[3]) {
    /* KI1's reset pair is168/360px (midpoint264), whereas the original
     * KI2 projected constructor starts at-24576/+24576 around world zero.
     * The full backdrop's435px midpoint is not the fighter reset origin. */
    world[0] = (float)((int64_t)x - 264 * 256) * 0.0000152f;
    world[1] = (float)y * 0.0000152f;
    world[2] = (float)((int64_t)z - 68608) * 0.0000152f;
}

void ki_stage_project_point(void *context, int32_t x, int32_t y, int32_t z, int32_t out[3]) {
    (void)context;
    assert(ki_stage_is_ki2_projected());
    float world[1][3];
    ki2_world(x, y, z, world[0]);
    KiLayeredCamera camera = ki2_projected_scene.actor_rig;
    camera.value[11] -= 8 * 65536;
    ki_layered_project_count(&camera, world, (int32_t (*)[3])out, 1);
}

void ki_stage_bridge_project_point(void *context, int32_t x, int32_t y, int32_t z, int32_t out[3]) {
    const KiGame *g = context;
    assert(g && ki2_has_bridge());
    int32_t raw_x = ki2_layered_host_x(x, g->simulation.camera_x_q8);
    ki2_layered_stage_actor_point(&ki2_bridge.camera, raw_x, y + ki2_bridge_ground(raw_x, 0), z,
                                  out);
}

/* Source101fc table, planar Z=0. Offset the original KI2 world into the
 * KI1 host's264px reset midpoint; no visual expansion is involved. Binding is
 * derived from the K2SV stage identity and retained scene target on restore. */
void ki_stage_bind_physics(KiGame *g) {
    if (!ki_stage_is_ki2()) {
        g->simulation.planar_world = (KiPlanarWorld){0};
        return;
    }
    if (!ki_stage_is_ki2_projected()) {
        /* Restore the native256px pair span in the corrected scenery frame.
         * Clamp the mover, not the idle opponent. The stage camera's authored
         * limits also bound the finite floor visible at either end. */
        const float factor = 65536.0f * 0.0000152000002344721f;
        int32_t low, high, offset;
        if (ki2_has_bridge()) {
            int32_t limit =
                120000 - (int64_t)120000 *
                             ki2_launch_camera_distance(&ki2_launch, ki2_bridge.camera.value[3]) /
                             180224;
            low = -limit;
            high = limit;
            offset = -264 * 256;
        } else {
            Ki2FlatCameraProfile profile;
            assert(ki2_scenery_flat_camera_profile(&ki2_prop_asset, ki2_prop_slot(selected),
                                                   &profile));
            low = profile.lower * 256;
            high = profile.upper * 256;
            offset = ki2_flat_world_x(0);
            if (selected == DESKTOP_STAGE_KI2_CASTLE) {
                low = ki2_castle.destruction.left_limit * 256;
                high = ki2_castle.destruction.right_limit * 256;
            }
            if (selected == DESKTOP_STAGE_KI2_MUSEUM) {
                low = ki2_museum.destruction.left_limit * 256;
                high = ki2_museum.destruction.right_limit * 256;
            }
        }
        g->simulation.planar_world =
            (KiPlanarWorld){.lower_x = (int32_t)lrintf(low / factor) - offset - 128 * 256,
                            .upper_x = (int32_t)lrintf(high / factor) - offset + 128 * 256,
                            .pair_limit_q8 = 256 * 256};
        return;
    }
    static const int32_t bounds[5][2] = {
        {-163840, 163840}, {-71680, 77824}, {-57344, 77824}, {-67584, 43008}, {-99328, 118784}};
    static const int32_t depth[5][2] = {
        {-8192, 5120}, {-65536, 65536}, {-49152, 49152}, {-41984, 69632}, {-256, 256}};
    unsigned slot = ki2_projected_asset.source_id - KI2_STAGE_DUNGEON;
    assert(slot < 5);
    g->simulation.planar_world =
        (KiPlanarWorld){.lower_x = bounds[slot][0] + 264 * 256,
                        .upper_x = bounds[slot][1] + 264 * 256,
                        .target_x = ki2_projected_scene.target[0] + 264 * 256,
                        .radius_q8 = 192 * 256,
                        .pair_limit_q8 = 384 * 256,
                        .lower_z = depth[slot][0],
                        .upper_z = depth[slot][1],
                        .target_z = ki2_projected_scene.target[2],
                        .depth_enabled = 1,
                        .depth_slot = (uint8_t)(slot + KI2_STAGE_DUNGEON)};
}

/* Copies the KI2 frame into the layered painter's pixels, and back. */
static void ki2_frame_to_layered(void) {
    for (unsigned i = 0; i < N; ++i) {
        layered_pixels[i] = (unsigned)ki2_frame[i * 2] | (unsigned)ki2_frame[i * 2 + 1] << 8;
    }
}

static void ki2_frame_from_layered(void) {
    for (unsigned i = 0; i < N; ++i) {
        ki2_frame[i * 2] = layered_pixels[i];
        ki2_frame[i * 2 + 1] = layered_pixels[i] >> 8;
    }
}

static void ki2_projected_tick(const KiGame *g, bool snap_camera) {
    /* Original56f8 enables an extra animation pass after a skipped draw.
     * Native fixed steps always advance this scene, even with sparse painting
     * or fighter hit stop, so they use the ordinary gate0 pass. */
    Ki2ProjectedInput input = {.shake = g->simulation.stage_shake,
                               .active = 0,
                               .high_launch = ki2_high_ultra(g),
                               .launch = &ki2_launch,
                               .hold_target = g->simulation.planar_world.clipped,
                               .snap = snap_camera};
    for (unsigned p = 0; p < 2; ++p) {
        float world[3];
        const KiFighter *f = &g->simulation.fighters[p];
        ki2_world(f->x_q8, f->elevation_q8, 68608 + f->depth_q8, world);
        for (unsigned j = 0; j < 3; ++j) {
            input.world[p][j] = (int32_t)lrintf(world[j] * 65536.0f);
        }
    }
    /* Original01088 publishes distance before034a8 updates the actors;
     * camera target/world points use their later poses. Do not substitute
     * a distance in rounded Q16 projection coordinates for this owner. */
    int32_t raw_position[2][2];
    for (unsigned p = 0; p < 2; ++p) {
        const KiFighter *f =
            g->simulation.tick ? &g->simulation.prior_fighters[p] : &g->simulation.fighters[p];
        raw_position[p][0] = f->x_q8;
        raw_position[p][1] = f->depth_q8;
    }
    input.separation =
        ki2_projected_fighter_distance(raw_position, g->simulation.separation_distance_q8);
    assert(ki2_projected_scene_step(&ki2_projected_scene, &ki2_projected_asset,
                                    &ki2_projected_constants, &input));
    ki2_tick = g->simulation.tick;
    ki2_ready = 1;
    ki2_composed = 0;
}

/* Original08984/03718 keep emitting and stepping while fighters stop. */
static void ki2_prop_effects_tick(void) {
    if (selected == DESKTOP_STAGE_KI2_MUSEUM) {
        ki2_museum_effects_tick(&ki2_museum);
    }
    if (selected == DESKTOP_STAGE_KI2_CASTLE) {
        ki2_museum_effects_tick(&ki2_castle);
    }
    if (selected == DESKTOP_STAGE_KI2_SPACESHIP) {
        ki2_spaceship_effects_flash_tick(&ki2_spaceship);
    }
    if (ki2_has_particles()) {
        if (ki2_has_fire()) {
            const int32_t position[3] = {-34816, 163840, -3072};
            assert(
                ki2_scenery_castle_emit(&ki2_fire.particles, position, ki2_fire_random, &ki2_fire));
        }
        for (unsigned i = 0; i < KI2_SCENERY_PARTICLES; ++i) {
            if (ki2_fire.particles.value[i][0]) {
                assert(ki2_scenery_particle_step(ki2_fire.particles.value[i], 0));
            }
        }
    }
}

static void ki2_jungle_ground_tick(void) {
    uint8_t occupied[200];
    for (unsigned i = 0; i < 200; ++i) {
        occupied[i] = ki2_fire.particles.value[i][0] != 0;
    }
    memset(ki2_ground_birth, 0, sizeof ki2_ground_birth);
    for (unsigned i = 0; i < 2; ++i) {
        assert(ki2_scenery_jungle_ground(&ki2_fire.particles, &ki2_ground_counter,
                                         ki2_screen_weather.intensity, ki2_fire.camera.value[0],
                                         ki2_fire_random, &ki2_fire));
    }
    /* Original0f61c/0f624 emits after this frame's particle painter.
     * Preserve those births in state, but first draw them next tick. */
    for (unsigned i = 0; i < 200; ++i) {
        if (!occupied[i] && ki2_fire.particles.value[i][0]) {
            ki2_ground_birth[i >> 3] |= (uint8_t)(1u << (i & 7));
        }
    }
}

/* Advances the props and their effects, with the rig they are projected through. */
static void ki2_props_scene_tick(const KiGame *g) {
    Ki2FlatCameraProfile profile;
    assert(ki2_scenery_flat_camera_profile(&ki2_prop_asset, ki2_prop_slot(selected), &profile));
    KiLayeredCamera prior_actor_camera = ki2_fire.camera;
    int32_t previous_x = ki2_fire.camera.value[3] ? ki2_fire.camera.value[0] : profile.initial_x;
    /* Retain the prior rig for published actor contact positions. Rebuild
     * the current rig from the same prior X after scenery changes limits;
     * never advance lag twice or publish prop projection early. */
    ki2_fire_camera(&ki2_fire, g);
    if (!prior_actor_camera.value[3]) {
        prior_actor_camera = ki2_fire.camera;
    }
    ki2_prop_tick(g, &prior_actor_camera);
    ki2_fire.camera.value[0] = previous_x;
    ki2_fire_camera(&ki2_fire, g);
    for (unsigned i = 2; i < 40; ++i) {
        if (ki2_prop_body(ki2_props.actor[i])) {
            ki2_scenery_prop_project_bob(ki2_props.actor[i], &ki2_fire.camera,
                                         selected == DESKTOP_STAGE_KI2_SHIP
                                             ? ki2_scenery_ship_bob_value(ki2_ship_phase)
                                             : 0);
        }
    }
    ki2_prop_effects_tick();
    if (ki2_screen_weather_index(selected)) {
        /* Native fights have no KI2 intro owner/global boot clock. Start
         * from boot phase zero on reset; retain every subsequent phase.
         * The source weather keeps running during actor hit stop. */
        assert(ki2_screen_weather_advance(&ki2_screen_weather, ki2_prop_slot(selected),
                                          ki2_weather_clock, ki2_fire.camera.value[0] - previous_x,
                                          0, ki2_fire_random, &ki2_fire));
    }
    if (selected == DESKTOP_STAGE_KI2_JUNGLE) {
        ki2_jungle_ground_tick();
    }
}

static void ki2_bridge_camera_tick(const KiGame *g, bool snap_camera) {
    KiLayeredCameraInput in = ki2_bridge_input(g);
    in.snap = snap_camera;
    int32_t target, step;
    KiLayeredCamera prior = ki2_bridge.camera;
    ki2_bridge.camera.value[3] = ki2_launch_camera_distance(&ki2_launch, prior.value[3]);
    assert(ki2_layered_camera_advance(&ki2_bridge.camera, &in, 0, &target, &step));
    int32_t world[2][3];
    for (unsigned p = 0; p < 2; ++p) {
        const KiFighter *f = &g->simulation.fighters[p];
        world[p][0] = (int32_t)lrintf((float)in.x[p] * 0.0000152f * 65536.0f);
        world[p][1] = 196608 + (int32_t)lrintf((float)f->elevation_q8 * 0.0000152f * 65536.0f);
        world[p][2] = (int32_t)lrintf((float)in.z[p] * 0.0000152f * 65536.0f);
    }
    ki2_launch_camera_apply(&ki2_launch, &ki2_bridge.camera, &prior, world, ki2_high_ultra(g), 1);
}

/* Paints shadows, particles and props over the scrolled backdrop. */
static void ki2_props_paint(const KiGame *g) {
    ki2_frame_to_layered();
    /* Original02934 walks actor indices backwards before body/particle
     * painter passes. Street's source-enabled props reflect on wet ground. */
    if (selected == DESKTOP_STAGE_KI2_STREET) {
        assert(ki2_street_reflections(layered_pixels));
    }
    if (ki2_has_fire() || selected == DESKTOP_STAGE_KI2_JUNGLE) {
        for (unsigned i = 40; i-- > 2;) {
            assert(ki2_scenery_castle_shadow(layered_pixels, ki2_props.actor[i], &ki2_asset));
        }
    }
    if (selected == DESKTOP_STAGE_KI2_MUSEUM) {
        for (unsigned i = 40; i-- > 2;) {
            assert(ki2_scenery_museum_shadow(layered_pixels, ki2_props.actor[i], &ki2_asset));
        }
    }
    if (ki2_has_particles()) {
        assert(ki2_fire_draw(layered_pixels, g, 0));
    }
    assert(ki2_prop_draw(layered_pixels, 0));
    ki2_frame_from_layered();
}

static void ki2_bridge_back_tick(const KiGame *g) {
    KiLayeredCameraInput in = ki2_bridge_input(g);
    int32_t air[2];
    for (unsigned p = 0; p < 2; ++p) {
        air[p] = g->simulation.fighters[p].airborne;
    }
    uint32_t phase = ki2_bridge.water_tick + (ki2_ready ? 1u : 0u);
    ki2_layered_stage_tick(&ki2_bridge, &ki2_bridge.camera, in.x, air, 0);
    ki2_bridge.water_tick = phase;
    ki2_frame_to_layered();
    assert(ki2_layered_stage_back(layered_pixels, &ki2_bridge_asset, &ki2_bridge));
    ki2_frame_from_layered();
}

static void stage_tick(const KiGame *g, bool snap_camera) {
    if (!ki_stage_is_ki2() || (ki2_ready && ki2_tick == g->simulation.tick)) {
        return;
    }
    if (ki_stage_is_ki2_projected() || ki2_has_bridge()) {
        ki2_launch_tick(g);
    }
    if (ki_stage_is_ki2_projected()) {
        ki2_projected_tick(g, snap_camera);
        return;
    }
    /* Original01ca0 and0f488 read the same5734 clock. Advance it once,
     * before either camera shake or scenery/weather observes this tick. */
    if (ki2_screen_weather_index(selected) && ki2_ready) {
        ++ki2_weather_clock;
    }
    if (selected == DESKTOP_STAGE_KI2_SPACESHIP) {
        ki2_spaceship_effects_camera_tick(&ki2_spaceship, ki2_weather_clock);
    }
    int vertical = selected == DESKTOP_STAGE_KI2_SPACESHIP && ki2_spaceship.draw_active
                       ? ki2_spaceship.draw_shake
                       : (g->simulation.camera_y_q8 - 218112) / 256;
    if (vertical < -7) {
        vertical = -7;
    }
    if (vertical > 7) {
        vertical = 7;
    }
    int source_shake = ki2_visual_shake(g);
    if (ki2_has_ship()) {
        /* Original01b84/01bd4: bob drives mode4's background shift, not rigY.
         * The original phase survives stage/round reset; save it separately. */
        source_shake = ki2_scenery_ship_bob(&ki2_ship_phase);
    }
    if (ki2_has_props()) {
        ki2_props_scene_tick(g);
    }
    if (ki2_has_bridge()) {
        ki2_bridge_camera_tick(g, snap_camera);
    }
    assert(ki2_stage_draw(&ki2_asset, &ki2_state, ki_stage_scroll(g->simulation.camera_x_q8),
                          vertical, source_shake, ki2_frame));
    if (ki2_has_props()) {
        memcpy(ki2_unlayered_frame, ki2_frame, sizeof ki2_frame);
        ki2_props_paint(g);
    }
    if (ki2_has_bridge()) {
        ki2_bridge_back_tick(g);
    }
    ki2_tick = g->simulation.tick;
    ki2_ready = 1;
}

void ki_stage_tick(const KiGame *g) {
    stage_tick(g, false);
}

static uint32_t host_word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void host_put(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = value >> (i * 8);
    }
}

static uint32_t host_hash(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    while (n--) {
        h = (h ^ *p++) * 16777619u;
    }
    return h;
}

enum { KI2_BRIDGE_STATE_BYTES = 3740 };

static int bridge_codec(Ki2LayeredStage *s, uint8_t *out, const uint8_t *in) {
    _Static_assert(sizeof(float) == 4, "Bridge state requires binary32");

    struct {
        void *data;
        unsigned count, floating;
    } parts[] = {{s->mesh.node, 600, 1},   {s->mesh.vertex, 135, 1}, {s->projected, 135, 0},
                 {s->camera.value, 13, 0}, {&s->water_tick, 1, 0},   {&s->initialized, 1, 0},
                 {s->actor_ground, 50, 1}};

    unsigned at = 0;
    for (unsigned i = 0; i < 7; ++i) {
        for (unsigned j = 0; j < parts[i].count; ++j) {
            uint8_t *p = (uint8_t *)parts[i].data + j * 4;
            uint32_t word;
            if (in) {
                word = host_word(in + at);
                if (parts[i].floating) {
                    float f;
                    memcpy(&f, &word, 4);
                    if (!isfinite(f)) {
                        return 0;
                    }
                }
                memcpy(p, &word, 4);
            } else {
                memcpy(&word, p, 4);
                host_put(out + at, word);
            }
            at += 4;
        }
    }
    if (in) {
        const int32_t *q = s->camera.value;
        if (q[3] < 58368 || q[3] > 8388608 || q[4] || q[6] || q[7] != 1966080 || q[8] != 524288 ||
            q[9] != 524288 || q[10] || q[11] || (q[12] & 0xffffff) != 45) {
            return 0;
        }
        if (q[0] < -524288 || q[0] > 524288 || q[1] < 0 || q[1] > 8388608 || q[2] < -524288 ||
            q[2] > 524288 || q[5] < 0 || q[5] > 94331) {
            return 0;
        }
    }
    return at == KI2_BRIDGE_STATE_BYTES && s->initialized == 1;
}

static int fire_codec(Ki2CastleFire *s, uint8_t *out, const uint8_t *in) {
    if (in) {
        memcpy(&s->particles, in, 5600);
    } else {
        memcpy(out, &s->particles, 5600);
    }
    for (unsigned i = 0; i < 200; ++i) {
        const uint8_t *p = s->particles.value[i];
        if (p[0] != 0 && p[0] != 7 && p[0] != 15) {
            return 0;
        }
        if (p[0] && (p[3] != 2 && p[3] != 9 && p[3] != 13)) {
            return 0;
        }
        if (p[0] && p[27] != 2) {
            return 0;
        }
        if (p[0]) {
            int32_t position[3];
            for (unsigned j = 0; j < 3; ++j) {
                uint32_t bits = host_word(p + 4 + j * 4);
                memcpy(&position[j], &bits, 4);
            }
            if (position[0] < -34816 || position[0] > 58112 || position[1] < 77568 ||
                position[1] > 179968 || position[2] < -3072 || position[2] > 65536) {
                return 0;
            }
            if ((p[0] == 15 && (p[1] > 23 || p[24] > 12 || (p[24] & 3))) ||
                (p[0] == 7 && (p[1] > 100 || p[24] == 255))) {
                return 0;
            }
        }
        if (!p[0]) {
            for (unsigned j = 0; j < 28; ++j) {
                if (p[j]) {
                    return 0;
                }
            }
        }
    }
    for (unsigned i = 0; i < 13; ++i) {
        if (in) {
            uint32_t bits = host_word(in + 5600 + i * 4);
            memcpy(&s->camera.value[i], &bits, 4);
        } else {
            host_put(out + 5600 + i * 4, (uint32_t)s->camera.value[i]);
        }
    }
    if (in) {
        s->random = host_word(in + 5652);
        s->entropy = host_word(in + 5656);
    } else {
        host_put(out + 5652, s->random);
        host_put(out + 5656, s->entropy);
    }
    const int32_t *c = s->camera.value;
    if (c[0] < 0 || c[0] > 784 * 230 || c[1] < 221184 - 128 * 256 || c[1] > 221184 + 127 * 256) {
        return 0;
    }
    const int32_t tail[] = {68608, 58368, 0, 3648, 0, 1966080, 524288, 524288, 0, 0, 0};
    return !memcmp(c + 2, tail, sizeof tail);
}

static uint32_t weather_validation_random(void *context);

static int castle_child_valid(const uint8_t *p, const Ki2SceneryPropAsset *a,
                              const Ki2SceneryDebrisAsset *d, const KiLayeredCamera *camera) {
    if (p[0] != 0x29 || p[0x63] < 1 || p[0x63] > 3) {
        return 0;
    }
    Ki2SceneryProps seed;
    if (!ki2_scenery_props_reset(&seed, a, 0) ||
        !ki2_scenery_debris_spawn(&seed, a, d, 6, 0x88007e28, p[0x63], 0x1000, -32, 0xc800c8,
                                  weather_validation_random, NULL)) {
        return 0;
    }
    const uint8_t *base = seed.actor[seed.count];
    uint8_t writable[256];
    unsigned max_frame = 0;
    if (!ki2_scenery_prop_script_info(a, 99 + p[0x63], host_word(p + 0x20), writable, &max_frame) ||
        !p[0x14] || p[0x14] > max_frame || host_word(p + 0x18) > 65535) {
        return 0;
    }
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = writable[j] || (j >= 4 && j < 0x1c) || (j >= 0x20 && j < 0x25) ||
                      (j >= 0x38 && j < 0x3c) || (j >= 0x58 && j < 0x5c) ||
                      (j >= 0x68 && j < 0x74) || (j >= 0x7c && j < 0x7e) ||
                      (j >= 0x80 && j < 0x82) || (j >= 0x84 && j < 0x86) || (j >= 0x98 && j < 0x9c);
        if (!mutable && p[j] != base[j]) {
            return 0;
        }
    }
    for (unsigned j = 0; j < 3; ++j) {
        uint32_t bits = host_word(p + 4 + j * 4);
        int32_t coordinate;
        memcpy(&coordinate, &bits, 4);
        if (coordinate < (j == 2 ? 0 : -262144) || coordinate > 524288) {
            return 0;
        }
    }
    uint32_t bits = host_word(p + 16);
    int32_t velocity;
    memcpy(&velocity, &bits, 4);
    unsigned x = p[0x58] | p[0x59] << 8, y = p[0x5a] | p[0x5b] << 8;
    uint32_t shrink = host_word(p + 0x38);
    if (velocity < -32768 || velocity > 32767 || host_word(p + 0x98) != host_word(p + 12) || !x ||
        x != y || x > 4096 || (x & 63) || (shrink && shrink != 0x00400040) ||
        (p[0x24] != 2 && p[0x24] != 254) || (host_word(p + 0x84) & 65535) > 543) {
        return 0;
    }
    for (unsigned j = 0; j < 2; ++j) {
        int heading = (int16_t)(p[0x7c + j * 4] | p[0x7d + j * 4] << 8);
        if (heading < -640 || heading > 640) {
            return 0;
        }
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    return !memcmp(projected + 0x68, p + 0x68, 12);
}

static int castle_pool_valid(const Ki2CastleEffects *f, const Ki2SceneryProps *s) {
    unsigned count[4] = {0};
    if (f->destruction.broken) {
        uint8_t zero[256] = {0};
        if (memcmp(s->actor[6], zero, 256)) {
            return 0;
        }
    } else if (s->actor[6][0] != 0x33) {
        return 0;
    }
    for (unsigned i = 11; i < 40; ++i) {
        if (s->actor[i][0]) {
            if (!f->destruction.broken || s->actor[i][0x63] < 1 || s->actor[i][0x63] > 3 ||
                ++count[s->actor[i][0x63]] > 4) {
                return 0;
            }
        }
    }
    return 1;
}

/* A Castle prop in slots 2..9: only its animation, sway, cooldown and impact
 * fields may change, and its script stays on its own sequence. */
static int castle_prop_valid(const uint8_t *p, const uint8_t *base, unsigned i,
                             const KiLayeredCamera *camera) {
    static const uint8_t groups[10] = {0, 0, 2, 3, 3, 4, 1, 5, 6, 8};
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = (j >= 0x14 && j < 0x24) || j == 0x1c || (j >= 0x2c && j < 0x2e) ||
                      (j >= 0x34 && j < 0x3c) || j == 0x44 || j == 0x45 ||
                      (j >= 0x68 && j < 0x74) || j == 0x8a || j == 0x8b || j == 0x8e || j == 0x97 ||
                      j == 0xda || j == 0xdb || j == 0xf8 || (j >= 12 && j < 16);
        if (!mutable && p[j] != base[j]) {
            fprintf(stderr, "KI2_PROP_STATE immutable index=%u field=%x got=%u expected=%u\n", i, j,
                    p[j], base[j]);
            return 0;
        }
    }
    if (host_word(p + 12) != host_word(base + 12) &&
        host_word(p + 12) != (host_word(base + 12) ^ 256u)) {
        fprintf(stderr, "KI2_PROP_STATE elevation index=%u\n", i);
        return 0;
    }
    if ((host_word(p + 0x34) & 65535) != groups[i] || !p[0x14] || p[0x14] > 21 || p[0x45] > 40 ||
        p[0xf8] > 19) {
        fprintf(stderr, "KI2_PROP_STATE fields index=%u group=%u frame=%u cooldown=%u impact=%u\n",
                i, host_word(p + 0x34) & 65535, p[0x14], p[0x45], p[0xf8]);
        return 0;
    }
    if ((p[0] == 50) && ((host_word(p + 0xda) & 65535) > 4096)) {
        return 0;
    }
    uint32_t pc = host_word(p + 0x20);
    if (p[0] != 50) {
        if (host_word(p + 0x18) > 65535) {
            return 0;
        }
        if ((i == 5 && pc != 0x8805ec5e) || (i == 6 && pc != 0x8805ec54) ||
            ((i == 7 || i == 8) && pc != 0x8805e92a) ||
            (i == 9 && (pc < 0x8805ec66 || pc > 0x8805ec78 || (pc & 1)))) {
            fprintf(stderr, "KI2_PROP_STATE sequence index=%u pc=%x\n", i, pc);
            return 0;
        }
    } else if (pc) {
        return 0;
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    if (memcmp(projected + 0x68, p + 0x68, 12)) {
        fprintf(stderr, "KI2_PROP_STATE projection index=%u\n", i);
        return 0;
    }
    return 1;
}

static int props_codec(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a,
                       const KiLayeredCamera *camera, const Ki2SceneryDebrisAsset *destruction,
                       uint8_t *out, const uint8_t *in) {
    if (in) {
        memcpy(s->actor, in, 10240);
        memcpy(s->order, in + 10240, 40);
        s->count = host_word(in + 10280);
        s->slot = host_word(in + 10284);
    }
    if (s->count != 11 || s->slot) {
        fprintf(stderr, "KI2_PROP_STATE identity count=%u slot=%u\n", s->count, s->slot);
        return 0;
    }
    Ki2SceneryProps initial;
    if (!ki2_scenery_props_reset(&initial, a, 0)) {
        return 0;
    }
    uint64_t seen = 0;
    for (unsigned i = 0; i < 40; ++i) {
        if (s->order[i] >= 40 || (seen & (1ull << s->order[i]))) {
            return 0;
        }
        seen |= 1ull << s->order[i];
    }
    for (unsigned i = 0; i < 40; ++i) {
        const uint8_t *p = s->actor[i];
        if (destruction && i == 6 && !p[0]) {
            uint8_t zero[256] = {0};
            if (memcmp(p, zero, 256)) {
                return 0;
            }
            continue;
        }
        if (destruction && i >= 11) {
            if (p[0]) {
                if (!castle_child_valid(p, a, destruction, camera)) {
                    return 0;
                }
            } else {
                uint8_t zero[256] = {0};
                if (memcmp(p, zero, 256)) {
                    return 0;
                }
            }
            continue;
        }
        if (i < 2 || i >= 10) {
            if (memcmp(p, initial.actor[i], 256)) {
                fprintf(stderr, "KI2_PROP_STATE unused index=%u\n", i);
                return 0;
            }
            continue;
        }
        if (!castle_prop_valid(p, initial.actor[i], i, camera)) {
            return 0;
        }
    }
    if (out) {
        memcpy(out, s->actor, 10240);
        memcpy(out + 10240, s->order, 40);
        host_put(out + 10280, s->count);
        host_put(out + 10284, s->slot);
    }
    return 1;
}

/* Ship v6 keeps its camera/phase and all17 prop actors. Castle v5 remains
 * byte-compatible and retains its more specific earlier validator. */
/* A Ship prop in slots 2..18: an ambient script, a swaying sign or a broken
 * object, changing only the fields its kind changes. */
static int ship_prop_valid(const uint8_t *p, const uint8_t *base, unsigned i,
                           const KiLayeredCamera *camera, int bob) {
    unsigned kind = p[0], ambient = kind == 0x23, sway = kind == 0x35 || kind == 0x36,
             broken = kind == 0x17;
    if (kind != base[0] || (!ambient && !sway && !broken)) {
        return 0;
    }
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = j == 0x14 || (j >= 0x34 && j < 0x36) || (j >= 0x68 && j < 0x74) ||
                      j == 0x44 || j == 0x45;
        if (ambient) {
            mutable |= (j >= 0x18 && j < 0x1d) || (j >= 0x20 && j < 0x24) ||
                       (j >= 0x2c && j < 0x2e) || j == 0x8a || j == 0x8b || j == 0x95;
        }
        if (sway) {
            mutable |= (j >= 0x38 && j < 0x3c) || j == 0xda || j == 0xdb || j == 0xf8;
        }
        if (kind == 0x35) {
            mutable |=
                (j >= 4 && j < 8) || (j >= 12 && j < 16) || j == 0x8e || j == 0x94 || j == 0x95;
        }
        if (broken) {
            mutable |= j == 0xb4;
        }
        if (!mutable && p[j] != base[j]) {
            return 0;
        }
    }
    if (p[0x44] > 1 || p[0x45] > 40) {
        return 0;
    }
    unsigned group = host_word(p + 0x34) & 65535, frame = p[0x14];
    uint32_t pc = host_word(p + 0x20);
    if (ambient) {
        if (group != base[0xe1] || p[0x95] || host_word(p + 0x18) > 65535) {
            return 0;
        }
        if (p[0x56] == 115) {
            if (pc != 0x8805ec54 || frame != 1) {
                return 0;
            }
        } else if (p[0x56] == 117) {
            if (pc < 0x8805ec98 || pc > 0x8805ed2c || (pc & 1) || !frame || frame > 15) {
                return 0;
            }
        } else {
            return 0;
        }
    } else if (sway) {
        if (pc || (host_word(p + 0xda) & 65535) > 4096 || !frame || frame > 17 ||
            group != base[0x56]) {
            return 0;
        }
        if (kind == 0x35) {
            if (p[0x8e] != 18 || p[0x94] != 6 || p[0x95] || p[0xf8] > 25 || (i != 13 && p[0xf8])) {
                return 0;
            }
            for (unsigned j = 4; j <= 12; j += 8) {
                if (host_word(p + j) != host_word(base + j) &&
                    host_word(p + j) != (host_word(base + j) ^ 256u)) {
                    return 0;
                }
            }
        } else if (p[0xf8]) {
            return 0;
        }
    } else {
        unsigned timer = p[0xb4];
        if (pc || group != 1 || timer >= 90 || (timer && timer < 12) ||
            frame != (timer ? timer / 3 : p[0xe0])) {
            return 0;
        }
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project_bob(projected, camera, bob);
    if (memcmp(projected + 0x68, p + 0x68, 12)) {
        return 0;
    }
    return 1;
}

static int ship_props_codec(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a,
                            const KiLayeredCamera *camera, int bob, uint8_t *out,
                            const uint8_t *in) {
    if (in) {
        memcpy(s->actor, in, 10240);
        memcpy(s->order, in + 10240, 40);
        s->count = host_word(in + 10280);
        s->slot = host_word(in + 10284);
    }
    if (s->count != 19 || s->slot != KI2_STAGE_SHIP) {
        return 0;
    }
    Ki2SceneryProps initial;
    if (!ki2_scenery_props_reset(&initial, a, 12)) {
        return 0;
    }
    uint64_t seen = 0;
    for (unsigned i = 0; i < 40; ++i) {
        if (s->order[i] >= 40 || (seen & (1ull << s->order[i]))) {
            return 0;
        }
        seen |= 1ull << s->order[i];
    }
    for (unsigned i = 0; i < 40; ++i) {
        const uint8_t *p = s->actor[i], *base = initial.actor[i];
        if (i < 2 || i >= 19) {
            if (memcmp(p, base, 256)) {
                return 0;
            }
            continue;
        }
        if (!p[0]) {
            uint8_t zero[256] = {0};
            if (i < 17 || memcmp(p, zero, 256)) {
                return 0;
            }
            continue;
        }
        if (!ship_prop_valid(p, base, i, camera, bob)) {
            return 0;
        }
    }
    if (out) {
        memcpy(out, s->actor, 10240);
        memcpy(out + 10240, s->order, 40);
        host_put(out + 10280, s->count);
        host_put(out + 10284, s->slot);
    }
    return 1;
}

static int ship_codec(KiLayeredCamera *camera, uint32_t *phase, Ki2SceneryProps *props,
                      const Ki2SceneryPropAsset *a, unsigned bobbed, uint8_t *out,
                      const uint8_t *in) {
    for (unsigned i = 0; i < 13; ++i) {
        if (in) {
            uint32_t bits = host_word(in + i * 4);
            memcpy(&camera->value[i], &bits, 4);
        } else {
            host_put(out + i * 4, (uint32_t)camera->value[i]);
        }
    }
    if (in) {
        *phase = host_word(in + 52);
    } else {
        host_put(out + 52, *phase);
    }
    const int32_t *c = camera->value,
                  tail[] = {68608, 58368, 0, 3648, 0, 1966080, 524288, 524288, 0, 0, 0};
    if (*phase >= 144 || c[0] < 0 || c[0] > 784 * 160 || c[1] < 221184 - 128 * 256 ||
        c[1] > 221184 + 127 * 256 || memcmp(c + 2, tail, sizeof tail)) {
        return 0;
    }
    return ship_props_codec(props, a, camera, bobbed ? ki2_scenery_ship_bob_value(*phase) : 0,
                            out ? out + 56 : NULL, in ? in + 56 : NULL);
}

/* v8 adds the five ambient overlay profiles. Weather/secondary births and
 * contacts remain outside these fixed constructor pools. */
static uint32_t weather_validation_random(void *context) {
    (void)context;
    return 1;
}

static int weather_child_valid(const uint8_t *p, const Ki2SceneryPropAsset *a,
                               const Ki2SceneryWeatherAsset *w, unsigned slot,
                               const KiLayeredCamera *camera) {
    if (!p[0]) {
        uint8_t zero[256] = {0};
        return !memcmp(p, zero, 256);
    }
    Ki2SceneryProps seed;
    if (!ki2_scenery_props_reset(&seed, a, slot)) {
        return 0;
    }
    unsigned parent = slot == KI2_STAGE_JUNGLE ? 8 : 2;
    seed.actor[parent][0x38] = 1;
    if (slot == KI2_STAGE_STREET) {
        uint8_t *q = seed.actor[parent];
        q[0] = 0x24;
        q[0x5b] = 64;
        host_put(q + 4, host_word(q + 4) - 3584);
        host_put(q + 12, host_word(q + 12) + 4608);
    }
    if (!ki2_scenery_weather_emit(&seed, a, w, parent, 0, 0, 0, weather_validation_random, NULL)) {
        return 0;
    }
    const uint8_t *base = seed.actor[seed.count];
    if (p[0] != base[0]) {
        return 0;
    }
    unsigned sequence = slot == KI2_STAGE_STREET   ? 106
                        : slot == KI2_STAGE_JUNGLE ? 79
                                                   : 69,
             max_frame = 0;
    uint8_t writable[256];
    if (!ki2_scenery_prop_script_info(a, sequence, host_word(p + 0x20), writable, &max_frame) ||
        !p[0x14] || p[0x14] > max_frame) {
        return 0;
    }
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = writable[j] || (j >= 4 && j < 8) || (j >= 12 && j < 0x1c) ||
                      (j >= 0x20 && j < 0x24) || (j >= 0x58 && j < 0x5c) ||
                      (j >= 0x68 && j < 0x74) || (j >= 0x7c && j < 0x7e) ||
                      (j >= 0x84 && j < 0x86) || j == 0x97 || j == 0xa0;
        if (!mutable && p[j] != base[j]) {
            return 0;
        }
    }
    unsigned speed = p[0x84] | p[0x85] << 8, scale_x = p[0x58] | p[0x59] << 8,
             scale_y = p[0x5a] | p[0x5b] << 8;
    int heading = (int16_t)(p[0x7c] | p[0x7d] << 8);
    if (speed > (slot == KI2_STAGE_STREET   ? 1278
                 : slot == KI2_STAGE_JUNGLE ? 767
                                            : 128) ||
        (heading != 80 && heading != -80) || !scale_x || scale_x > 32768 || scale_y > 32768 ||
        p[0xa0] || p[0x97] > 62) {
        return 0;
    }
    if (slot == KI2_STAGE_STREET) {
        if (speed < 768 || heading != 80 || scale_x != scale_y || (scale_x & 127)) {
            return 0;
        }
        for (unsigned j = 0; j < 3; ++j) {
            uint32_t bits = host_word(p + 4 + j * 4);
            int32_t coordinate;
            memcpy(&coordinate, &bits, 4);
            if (coordinate < -262144 || coordinate > 524288) {
                return 0;
            }
        }
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    return !memcmp(projected + 0x68, p + 0x68, 12);
}

static int glow_child_valid(const uint8_t *p, const Ki2SceneryPropAsset *a,
                            const KiLayeredCamera *camera) {
    uint8_t writable[256];
    unsigned max_frame = 0;
    if (!ki2_scenery_prop_script_info(a, 76, host_word(p + 0x20), writable, &max_frame) ||
        !p[0x14] || p[0x14] > max_frame || p[0x97] > 62) {
        return 0;
    }
    static const unsigned parents[3] = {5, 6, 8};
    unsigned matching = 0;
    for (unsigned k = 0; k < 3; ++k) {
        Ki2SceneryProps seed;
        if (!ki2_scenery_props_reset(&seed, a, 3) ||
            !ki2_scenery_glow_spawn(&seed, a, parents[k], 0xc800c8)) {
            return 0;
        }
        const uint8_t *base = seed.actor[seed.count];
        unsigned equal = 1;
        for (unsigned j = 0; j < 256; ++j) {
            int mutable = writable[j] || (j >= 0x14 && j < 0x1c) || (j >= 0x20 && j < 0x24) ||
                          (j >= 0x68 && j < 0x74) || j == 0x97;
            if (!mutable && p[j] != base[j]) {
                equal = 0;
            }
        }
        matching |= equal;
    }
    if (!matching || p[0x3a] > 1) {
        return 0;
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    return !memcmp(projected + 0x68, p + 0x68, 12);
}

static int stone_invalid(unsigned line) {
    fprintf(stderr, "KI2_STONE_STATE validation line=%u\n", line);
    return 0;
}

static int stone_child_valid(const uint8_t *p, const Ki2SceneryPropAsset *a,
                             const Ki2SceneryDebrisAsset *d, const KiLayeredCamera *camera) {
    if (!p[0]) {
        uint8_t zero[256] = {0};
        return !memcmp(p, zero, 256);
    }
    if (!d || (p[0] != 0x29 && p[0] != 0x2f)) {
        return stone_invalid(__LINE__);
    }
    Ki2SceneryProps seed;
    if (!ki2_scenery_props_reset(&seed, a, 11) ||
        !ki2_scenery_debris_spawn(&seed, a, d, 4, 0x88007e10, 0, 0x3000, 0, 0xc800c8,
                                  weather_validation_random, NULL)) {
        return stone_invalid(__LINE__);
    }
    uint8_t *base = seed.actor[seed.count];
    unsigned sequence = p[0] == 0x29 ? 113 : 67;
    if (p[0] == 0x2f) {
        base[0] = 0x2f;
        host_put(base + 0x38, 0x04000400);
        host_put(base + 0xd4, 0xff802800);
        host_put(base + 0x20, 0);
        base[0x56] = 67;
        base[0x61] = 0;
        host_put(base + 12, 0);
        host_put(base + 0x98, 0);
        Ki2SceneryContact empty = {0};
        if (!ki2_scenery_prop_step(&seed, a, seed.count, &empty)) {
            return stone_invalid(__LINE__);
        }
    }
    uint8_t writable[256];
    unsigned max_frame = 0;
    if (!ki2_scenery_prop_script_info(a, sequence, host_word(p + 0x20), writable, &max_frame) ||
        !p[0x14] || p[0x14] > max_frame) {
        return stone_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = writable[j] || (j >= 4 && j < 0x1c) || (j >= 0x20 && j < 0x25) ||
                      (j >= 0x2c && j < 0x2e) || (j >= 0x34 && j < 0x3c) ||
                      (j >= 0x58 && j < 0x5c) || (j >= 0x68 && j < 0x74) ||
                      (j >= 0x7c && j < 0x7e) || (j >= 0x80 && j < 0x82) ||
                      (j >= 0x84 && j < 0x86) || (j >= 0x8a && j < 0x8c) || (j >= 0x98 && j < 0x9c);
        if (!mutable && p[j] != base[j]) {
            fprintf(stderr, "KI2_STONE_STATE field=%x got=%u expected=%u\n", j, p[j], base[j]);
            return stone_invalid(__LINE__);
        }
    }
    for (unsigned j = 0; j < 2; ++j) {
        int32_t coordinate;
        uint32_t bits = host_word(p + 4 + j * 4);
        memcpy(&coordinate, &bits, 4);
        if (coordinate < -262144 || coordinate > 524288) {
            return stone_invalid(__LINE__);
        }
    }
    int32_t height, velocity;
    uint32_t bits = host_word(p + 12);
    memcpy(&height, &bits, 4);
    bits = host_word(p + 16);
    memcpy(&velocity, &bits, 4);
    if (height < 0 || height > 262144 || velocity < -32768 || velocity > 32768 ||
        (p[0x24] != 2 && p[0x24] != 254) || (host_word(p + 0x84) & 65535) > 543) {
        return stone_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 2; ++j) {
        int heading = (int16_t)(p[0x7c + j * 4] | p[0x7d + j * 4] << 8);
        if (heading < -512 || heading > 512) {
            return stone_invalid(__LINE__);
        }
    }
    if (p[0] == 0x29) {
        if (host_word(p + 0x58) != 0x10001000 || host_word(p + 0x38) ||
            host_word(p + 0x98) != (uint32_t)height || p[0x94] != 20) {
            return stone_invalid(__LINE__);
        }
    } else {
        unsigned x = p[0x58] | p[0x59] << 8, y = p[0x5a] | p[0x5b] << 8;
        uint32_t v = host_word(p + 0x38);
        if (height || host_word(p + 0x98) || x < 512 || x > 12288 || y < 512 || y > 12288 ||
            (v != 0x04000400 && v != 0xff80ff80) || p[0x94] != 96) {
            return stone_invalid(__LINE__);
        }
    }
    uint8_t expected[256];
    memcpy(expected, base, 256);
    if (!ki2_scenery_prop_sequence_init(expected, a, sequence) ||
        memcmp(p + 0x34, expected + 0x34, 2) || p[0x97] > 62) {
        return stone_invalid(__LINE__);
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    return !memcmp(projected + 0x68, p + 0x68, 12);
}

/* v27 adds the nonzero-subtype stone fragments and their landing bursts.
 * Reconstruct each immutable template rather than accepting arbitrary actors. */
/* Original085c8 adds the two scale halfwords as one word. During retreat,
 * the low-half carry makes Y differ from X. Whether a landing burst's packed
 * scale and growth are reachable from its start. */
static int stone_burst_scale_reachable(const uint8_t *p, unsigned secondary) {
    uint32_t growth = host_word(p + 0x38);
    uint32_t packed = secondary ? 0x08000800 : 0x10001000,
             delta = secondary ? 0x01000100 : 0x02000200;
    unsigned reachable = 0;
    for (unsigned tick = 0; tick < 256; ++tick) {
        packed += delta;
        unsigned scale = packed & 0x7fff;
        if (scale < 512) {
            break;
        }
        if (scale >= (secondary ? 4096 : 7168)) {
            delta = secondary ? 0xffc0ffc0 : 0xffa0ffa0;
        }
        if (packed == host_word(p + 0x58) && delta == growth) {
            reachable = 1;
            break;
        }
    }
    return reachable;
}

static int stone_body_child_profile(const uint8_t *p, const Ki2SceneryPropAsset *a,
                                    const Ki2SceneryDebrisAsset *d, const KiLayeredCamera *camera,
                                    unsigned secondary) {
    if ((p[0] != 0x29 && p[0] != 0x2f) || p[0x63] < 1 || p[0x63] > 3) {
        return 0;
    }
    Ki2SceneryProps seed;
    if (!ki2_scenery_props_reset(&seed, a, 11) ||
        !ki2_scenery_debris_spawn(&seed, a, d, 2, secondary ? 0x88007df8 : 0x88007de0, p[0x63], 0,
                                  0, 0xc800c8, weather_validation_random, NULL)) {
        return 0;
    }
    uint8_t *base = seed.actor[seed.count];
    unsigned sequence = 99 + p[0x63];
    if (p[0] == 0x2f) {
        base[0] = 0x2f;
        host_put(base + 0x38, secondary ? 0x01000100 : 0x02000200);
        host_put(base + 0xd4, secondary ? 0xffc01000 : 0xffa01c00);
        host_put(base + 0x20, 0);
        base[0x56] = 67;
        base[0x61] = 0;
        host_put(base + 12, 0);
        host_put(base + 0x98, 0);
        sequence = 67;
        Ki2SceneryContact empty = {0};
        if (!ki2_scenery_prop_step(&seed, a, seed.count, &empty)) {
            return 0;
        }
    }
    unsigned newborn = p[0] == 0x29 && !p[0x14] && !host_word(p + 0x18) &&
                       host_word(p + 0x20) == host_word(base + 0x20);
    uint8_t writable[256];
    unsigned max_frame = 0;
    if (!ki2_scenery_prop_script_info(a, sequence, newborn ? 0 : host_word(p + 0x20), writable,
                                      &max_frame) ||
        (!newborn && (!p[0x14] || p[0x14] > max_frame)) || host_word(p + 0x18) > 65535) {
        return 0;
    }
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = writable[j] || (j >= 4 && j < 0x1c) || (j >= 0x20 && j < 0x25) ||
                      (j >= 0x2c && j < 0x2e) || (j >= 0x38 && j < 0x3c) ||
                      (j >= 0x58 && j < 0x5c) || (j >= 0x68 && j < 0x74) ||
                      (j >= 0x7c && j < 0x7e) || (j >= 0x80 && j < 0x82) ||
                      (j >= 0x84 && j < 0x86) || (j >= 0x98 && j < 0x9c);
        if (!mutable && p[j] != base[j]) {
            return 0;
        }
    }
    for (unsigned j = 0; j < 3; ++j) {
        int32_t v;
        uint32_t bits = host_word(p + 4 + j * 4);
        memcpy(&v, &bits, 4);
        if (v < (j == 2 ? 0 : -262144) || v > (j == 2 ? 262144 : 524288)) {
            return 0;
        }
    }
    int32_t velocity;
    uint32_t bits = host_word(p + 16);
    memcpy(&velocity, &bits, 4);
    if (velocity < -32768 || velocity > 32768 || (p[0x24] != 2 && p[0x24] != 254) ||
        (host_word(p + 0x84) & 65535) > 543 || p[0x97] > 62) {
        return 0;
    }
    for (unsigned j = 0; j < 2; ++j) {
        int heading = (int16_t)(p[0x7c + j * 4] | p[0x7d + j * 4] << 8);
        if (heading < -896 || heading > 896) {
            return 0;
        }
    }
    unsigned x = p[0x58] | p[0x59] << 8, y = p[0x5a] | p[0x5b] << 8;
    if (p[0] == 0x29) {
        if (x != (secondary ? 2048 : 4096) || x != y || host_word(p + 0x38) ||
            host_word(p + 0x98) != (newborn ? 0 : host_word(p + 12)) || p[0x94]) {
            return 0;
        }
    } else {
        if (host_word(p + 12) || host_word(p + 0x98) || p[0x94] != 96 ||
            !stone_burst_scale_reachable(p, secondary)) {
            return 0;
        }
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    return !memcmp(projected + 0x68, p + 0x68, 12);
}

static int stone_body_actor(const uint8_t *p) {
    return (p[0] == 0x29 && p[0x63]) || (p[0] == 0x2f && host_word(p + 0xd4) != 0xff802800);
}

static int stone_bodies_valid(const Ki2SceneryProps *s, unsigned broken) {
    if (broken != 0 && broken != 5) {
        return 0;
    }
    unsigned terminal = s->actor[2][0x56] == 6 || s->actor[3][0x56] == 6;
    if (terminal != (broken == 5)) {
        return 0;
    }
    if (s->actor[2][0x56] == 1 && s->actor[3][0x56] == 1) {
        for (unsigned i = s->count; i < 40; ++i) {
            if (stone_body_actor(s->actor[i])) {
                return 0;
            }
        }
    }
    return 1;
}

static int stone_particles_codec(Ki2SceneryParticles *s, uint8_t *out, const uint8_t *in) {
    if (in) {
        memcpy(s, in, sizeof *s);
    }
    for (unsigned i = 0; i < 200; ++i) {
        const uint8_t *p = s->value[i];
        uint8_t expected[28] = {0};
        if (p[0]) {
            if (p[0] != 14 || p[1] > 15 || p[24] > 15 || p[1] + p[24] != 15 || p[3] != 9 ||
                p[27] != 2) {
                return stone_invalid(__LINE__);
            }
            expected[0] = 14;
            expected[1] = p[1];
            expected[3] = 9;
            memcpy(expected + 4, p + 4, 12);
            expected[18] = 12;
            expected[24] = p[24];
            expected[27] = 2;
            int v = -12 * p[24];
            expected[16] = (uint8_t)v;
            expected[17] = (uint8_t)((unsigned)v >> 8);
            for (unsigned j = 0; j < 3; ++j) {
                uint32_t bits = host_word(p + 4 + j * 4);
                int32_t x;
                memcpy(&x, &bits, 4);
                if (x < (j == 2 ? -2048 : -262144) || x > (j == 2 ? 262144 : 524288)) {
                    return stone_invalid(__LINE__);
                }
            }
        }
        if (memcmp(p, expected, 28)) {
            return stone_invalid(__LINE__);
        }
    }
    if (out) {
        memcpy(out, s, sizeof *s);
    }
    return 1;
}

/* Jungle's separate small-particle pool; no actor pointers or draw flags. */
static int jungle_ground_particle_valid(const uint8_t *p) {
    unsigned type = p[0], limit = type == 12 ? 9 : 19, increment = type == 12 ? 4 : 2;
    if ((type != 12 && type != 13) || p[1] > limit) {
        return 0;
    }
    int32_t x, z;
    uint32_t bits = host_word(p + 4);
    memcpy(&x, &bits, 4);
    bits = host_word(p + 8);
    memcpy(&z, &bits, 4);
    if (x < -65536 || x > 198400 || z < 61440 || z > 112384 || (z - 61440) % 128) {
        return 0;
    }
    if (type == 13 && (x < 24576 || z < 79872 || (z - 61440) % 256)) {
        return 0;
    }
    if (type == 12 && z > 77696 && (z < 79872 || x < -4096 || x >= 24576 || (z - 61440) % 256)) {
        return 0;
    }
    uint8_t expected[28] = {0};
    expected[0] = p[0];
    expected[1] = p[1];
    expected[3] = (uint8_t)(type == 12 ? 10 : 0);
    memcpy(expected + 4, p + 4, 8);
    expected[24] = (uint8_t)((limit - p[1]) * increment);
    expected[25] = (uint8_t)(type == 12 ? 15 : 14);
    expected[26] = (uint8_t)increment;
    expected[27] = 2;
    return !memcmp(p, expected, 28);
}

static int jungle_ground_birth_valid(const Ki2SceneryParticles *s, const uint8_t *mask) {
    unsigned count = 0;
    for (unsigned i = 0; i < 200; ++i) {
        if (mask[i >> 3] & (1u << (i & 7))) {
            const uint8_t *p = s->value[i];
            if (!jungle_ground_particle_valid(p) || p[1] != (p[0] == 12 ? 9 : 19)) {
                return 0;
            }
            ++count;
        }
    }
    return count <= 2;
}

static int jungle_particles_codec(Ki2SceneryParticles *s, unsigned ground, uint8_t *out,
                                  const uint8_t *in) {
    if (in) {
        memcpy(s, in, sizeof *s);
    }
    for (unsigned i = 0; i < KI2_SCENERY_PARTICLES; ++i) {
        const uint8_t *p = s->value[i];
        uint8_t expected[28] = {0};
        if (ground && (p[0] == 12 || p[0] == 13)) {
            if (!jungle_ground_particle_valid(p)) {
                return 0;
            }
            continue;
        }
        if (p[0]) {
            unsigned type = p[0], limit = type == 10 ? 160 : 220;
            if (type != 10 && type != 11) {
                return 0;
            }
            if (p[1] >= limit || p[3] != 206 || (p[27] != 2 && p[27] != 254)) {
                return 0;
            }
            unsigned age = limit - p[1], phase = type == 10 ? (age * 2) % 64 : age % 40;
            if (p[24] != phase || (p[18] | p[19] << 8) != (type == 10 ? 32 : 16)) {
                return 0;
            }
            int velocity = (int16_t)(p[16] | p[17] << 8), possible = 0;
            if (type == 10) {
                int initial = velocity + (int)age * 32;
                possible = initial >= 320 && initial <= 830 && !(initial & 1);
            } else {
                for (int initial = 320; initial <= 575 && !possible; ++initial) {
                    int v = initial;
                    for (unsigned t = 0; t < age; ++t) {
                        if (v - 16 >= -288) {
                            v -= 16;
                        }
                    }
                    possible = v == velocity;
                }
            }
            if (!possible) {
                return 0;
            }
            int vx = (int16_t)(p[20] | p[21] << 8), vz = (int16_t)(p[22] | p[23] << 8);
            if (vx < -640 || vx > 637 || vz < -640 || vz > 125) {
                return 0;
            }
            for (unsigned j = 0; j < 3; ++j) {
                uint32_t bits = host_word(p + 4 + j * 4);
                int32_t value;
                memcpy(&value, &bits, 4);
                if (value < (j == 2 ? -524288 : -262144) || value > (j == 2 ? 262144 : 524288)) {
                    return 0;
                }
            }
            expected[0] = p[0];
            expected[1] = p[1];
            expected[3] = 206;
            memcpy(expected + 4, p + 4, 20);
            expected[24] = (uint8_t)phase;
            expected[27] = p[27];
        }
        if (memcmp(p, expected, 28)) {
            return 0;
        }
    }
    if (out) {
        memcpy(out, s, sizeof *s);
    }
    return 1;
}

static int ambient_invalid(unsigned line) {
    fprintf(stderr, "KI2_AMBIENT_STATE validation line=%u\n", line);
    return 0;
}

static int street_fragment_valid(const uint8_t *p, const Ki2SceneryPropAsset *a,
                                 const Ki2SceneryDebrisAsset *d, const KiLayeredCamera *camera,
                                 unsigned profile) {
    if (p[0] != 0x29 || p[0x63] < 1 || p[0x63] > (profile == 1 ? 4 : 3)) {
        return ambient_invalid(__LINE__);
    }
    Ki2SceneryProps seed;
    if (!ki2_scenery_props_reset(&seed, a, 15) ||
        !ki2_scenery_debris_spawn(&seed, a, d,
                                  profile == 1   ? 4
                                  : profile == 2 ? 9
                                                 : 2,
                                  profile == 1   ? 0x88007d98
                                  : profile == 2 ? 0x88007db0
                                                 : 0x88007dc8,
                                  p[0x63], profile ? 0x3000 : 0, 0, 0xc800c8,
                                  weather_validation_random, NULL)) {
        return ambient_invalid(__LINE__);
    }
    uint8_t base[256];
    memcpy(base, seed.actor[seed.count], 256);
    unsigned sequence = (profile == 2 ? 102 : 99) + p[0x63], max_frame = 0;
    uint8_t writable[256];
    if (profile == 1) {
        unsigned match = 0;
        for (unsigned q = 92; q <= 94; ++q) {
            uint8_t expected[256];
            memcpy(expected, base, 256);
            if (!ki2_scenery_prop_sequence_init(expected, a, q) ||
                memcmp(expected + 0x34, p + 0x34, 2)) {
                continue;
            }
            if (ki2_scenery_prop_script_info(a, q, host_word(p + 0x20), writable, &max_frame)) {
                sequence = q;
                match = 1;
                base[0x1c] = expected[0x1c];
                memcpy(base + 0x34, expected + 0x34, 2);
                memcpy(base + 0x8a, expected + 0x8a, 2);
                break;
            }
        }
        if (!match) {
            return ambient_invalid(__LINE__);
        }
    }
    if (!ki2_scenery_prop_script_info(a, sequence, host_word(p + 0x20), writable, &max_frame) ||
        !p[0x14] || p[0x14] > max_frame) {
        return ambient_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = writable[j] || (j >= 4 && j < 0x1c) || (j >= 0x20 && j < 0x25) ||
                      (j >= 0x2c && j < 0x2e) || (j >= 0x38 && j < 0x3c) ||
                      (j >= 0x58 && j < 0x5c) || (j >= 0x68 && j < 0x74) ||
                      (j >= 0x7c && j < 0x7e) || (j >= 0x80 && j < 0x82) ||
                      (j >= 0x84 && j < 0x86) || (j >= 0x98 && j < 0x9c);
        if (!mutable && p[j] != base[j]) {
            return ambient_invalid(__LINE__);
        }
    }
    for (unsigned j = 0; j < 3; ++j) {
        uint32_t bits = host_word(p + 4 + j * 4);
        int32_t coordinate;
        memcpy(&coordinate, &bits, 4);
        if (coordinate < (j == 2 ? 0 : -262144) || coordinate > 524288) {
            return ambient_invalid(__LINE__);
        }
    }
    int32_t velocity;
    uint32_t bits = host_word(p + 16);
    memcpy(&velocity, &bits, 4);
    unsigned x = p[0x58] | p[0x59] << 8, y = p[0x5a] | p[0x5b] << 8;
    uint32_t shrink = host_word(p + 0x38);
    if (velocity < -32768 || velocity > 32768 || host_word(p + 0x98) != host_word(p + 12) || !x ||
        x > (profile == 1 ? 3328 : 6144) || x != y || (x & 63) ||
        (shrink && shrink != 0x00400040) || (p[0x24] != 2 && p[0x24] != 254) ||
        (host_word(p + 0x84) & 65535) > 543) {
        return ambient_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 2; ++j) {
        int heading = (int16_t)(p[0x7c + j * 4] | p[0x7d + j * 4] << 8);
        if (heading < -896 || heading > 896) {
            return ambient_invalid(__LINE__);
        }
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    return !memcmp(projected + 0x68, p + 0x68, 12);
}

/* v28's two linked type35 bodies. The raw PC0 state is the original
 * post-contact transition before sequence99 initializes on its next update. */
static int street_sign_valid(const uint8_t *p, const uint8_t *base, const Ki2SceneryProps *s,
                             const Ki2SceneryPropAsset *a, const KiLayeredCamera *camera,
                             unsigned index) {
    unsigned broken = p[0x56] == 99, transition = broken && !host_word(p + 0x20), timer = p[0xf8];
    if ((!broken && p[0x56] != base[0x56]) || p[0xa0] != broken || p[0x44] > 1 || timer > 29) {
        return ambient_invalid(__LINE__);
    }
    if (broken) {
        if (p[0xe0] || p[0x45] != 40 || (transition && timer != 29) ||
            (index == 10 && !s->actor[9][0xa0])) {
            return ambient_invalid(__LINE__);
        }
    } else {
        unsigned armed = index == 9 || s->actor[9][0xa0];
        if (p[0xe0] != (armed ? 0x82 : 0) || timer || p[0x45] > (index == 9 ? 0 : 104)) {
            return ambient_invalid(__LINE__);
        }
        if (index == 9 || !armed) {
            if (p[0x44] || p[0x45]) {
                return ambient_invalid(__LINE__);
            }
        } else if (p[0x44] != s->actor[9][0x44]) {
            return ambient_invalid(__LINE__);
        }
    }
    uint32_t flip = broken && (((30 - timer) / 2) & 1) ? 256 : 0;
    if (host_word(p + 4) != (host_word(base + 4) ^ flip) ||
        host_word(p + 8) != host_word(base + 8) ||
        host_word(p + 12) != ((host_word(base + 12) + (broken ? 2048 : 0)) ^ flip)) {
        return ambient_invalid(__LINE__);
    }
    unsigned sequence = broken && !transition ? 99 : base[0x56], max_frame = 0;
    uint8_t writable[256], expected[256];
    memcpy(expected, base, 256);
    if (index == 9) {
        host_put(expected + 0x98, 0x3000);
    }
    if (!ki2_scenery_prop_sequence_init(expected, a, sequence) ||
        !ki2_scenery_prop_script_info(
            a, sequence, transition ? host_word(expected + 0x20) + 2 : host_word(p + 0x20),
            writable, &max_frame) ||
        !p[0x14] || p[0x14] > max_frame || host_word(p + 0x18) > 65535 ||
        (!transition && broken && p[0x14] == 2)) {
        return ambient_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = writable[j] || (j >= 4 && j < 8) || (j >= 12 && j < 0x1c) ||
                      (j >= 0x20 && j < 0x24) || j == 0x44 || j == 0x45 || j == 0x56 ||
                      (j >= 0x68 && j < 0x74) || j == 0xa0 || j == 0xe0 || j == 0xf8;
        if (!mutable && p[j] != expected[j]) {
            return ambient_invalid(__LINE__);
        }
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    return !memcmp(projected + 0x68, p + 0x68, 12);
}

/* A transformed emitter retains the sign's last projected anchor. Its camera
 * is historical, so admit only the original sign's bounded camera envelope;
 * do not reinterpret this stale anchor as the shifted emitter's projection. */
static int street_emitter_restore(uint8_t restored[256], const uint8_t *p, const uint8_t *base,
                                  const KiLayeredCamera *camera) {
    if (p[0x5b] != 64 || p[0xe0] || p[0xa0] != 1 || p[0xf8] != 29 || p[0x44] > 1 || p[0x45] != 40 ||
        host_word(p + 4) != host_word(base + 4) - 3584 ||
        host_word(p + 12) != host_word(base + 12) + 4608) {
        return ambient_invalid(__LINE__);
    }
    int32_t low[3] = {INT32_MAX, INT32_MAX, INT32_MAX}, high[3] = {INT32_MIN, INT32_MIN, INT32_MIN};
    for (unsigned corner = 0; corner < 4; ++corner) {
        KiLayeredCamera c = *camera;
        c.value[0] = corner & 1 ? 784 * 260 : 0;
        c.value[1] = 218112 + (corner & 2 ? 127 : -128) * 256;
        uint8_t q[256];
        memcpy(q, base, 256);
        ki2_scenery_prop_project(q, &c);
        for (unsigned j = 0; j < 3; ++j) {
            int32_t value;
            uint32_t bits = host_word(q + 0x68 + j * 4);
            memcpy(&value, &bits, 4);
            if (value < low[j]) {
                low[j] = value;
            }
            if (value > high[j]) {
                high[j] = value;
            }
        }
    }
    for (unsigned j = 0; j < 3; ++j) {
        int32_t value;
        uint32_t bits = host_word(p + 0x68 + j * 4);
        memcpy(&value, &bits, 4);
        if (value < low[j] || value > high[j]) {
            return ambient_invalid(__LINE__);
        }
    }
    memcpy(restored, p, 256);
    restored[0] = base[0];
    restored[0x5b] = base[0x5b];
    restored[0xe0] = base[0xe0];
    restored[0xa0] = restored[0xf8] = restored[0x44] = restored[0x45] = 0;
    host_put(restored + 4, host_word(base + 4));
    host_put(restored + 12, host_word(base + 12));
    ki2_scenery_prop_project(restored, camera);
    return 1;
}

static int museum_child_valid(const uint8_t *p, const Ki2SceneryPropAsset *a,
                              const Ki2SceneryDebrisAsset *d, const KiLayeredCamera *camera) {
    if (p[0] != 0x29 || p[0x63] != 1) {
        return ambient_invalid(__LINE__);
    }
    Ki2SceneryProps seed;
    if (!ki2_scenery_props_reset(&seed, a, 4) ||
        !ki2_scenery_debris_spawn(&seed, a, d, 2, 0x88007e40, 1, 0x1000, -32, 0xc800c8,
                                  weather_validation_random, NULL)) {
        return ambient_invalid(__LINE__);
    }
    const uint8_t *base = seed.actor[seed.count];
    uint8_t writable[256];
    unsigned max_frame = 0;
    unsigned newborn =
        !p[0x14] && !host_word(p + 0x18) && host_word(p + 0x20) == host_word(base + 0x20);
    if (!ki2_scenery_prop_script_info(a, 116, newborn ? 0 : host_word(p + 0x20), writable,
                                      &max_frame) ||
        (!newborn && (!p[0x14] || p[0x14] > max_frame)) || host_word(p + 0x18) > 65535) {
        return ambient_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = writable[j] || (j >= 4 && j < 0x1c) || (j >= 0x20 && j < 0x25) ||
                      (j >= 0x3c && j < 0x40) || (j >= 0x58 && j < 0x5c) ||
                      (j >= 0x68 && j < 0x74) || (j >= 0x7c && j < 0x7e) ||
                      (j >= 0x80 && j < 0x82) || (j >= 0x84 && j < 0x86);
        if (!mutable && p[j] != base[j]) {
            return ambient_invalid(__LINE__);
        }
    }
    for (unsigned j = 0; j < 3; ++j) {
        uint32_t bits = host_word(p + 4 + j * 4);
        int32_t coordinate;
        memcpy(&coordinate, &bits, 4);
        if (coordinate < (j == 2 ? 0 : -262144) || coordinate > 524288) {
            return ambient_invalid(__LINE__);
        }
    }
    unsigned x = p[0x58] | p[0x59] << 8, y = p[0x5a] | p[0x5b] << 8;
    if (x != y || (x != 8192 && x != 5888 && x != 2560 && x != 4096) ||
        (p[0x24] != 2 && p[0x24] != 254) || host_word(p + 0x98) || host_word(p + 0x38) ||
        (host_word(p + 0x84) & 65535) > 543) {
        return ambient_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 2; ++j) {
        int heading = (int16_t)(p[0x7c + j * 4] | p[0x7d + j * 4] << 8);
        if (heading < -32 || heading > 32) {
            return ambient_invalid(__LINE__);
        }
    }
    if (newborn) {
        unsigned v = host_word(p + 16);
        if (v < 512 || v > 1150 || host_word(p + 0x3c) != 48 || p[0x94] || p[0x95] || p[0x8e]) {
            return ambient_invalid(__LINE__);
        }
    } else if (host_word(p + 16) != 64 || host_word(p + 0x3c) || p[0x8e] != 6 ||
               !((p[0x94] == 4 && p[0x95] == 1) || (p[0x94] == 144 && !p[0x95]))) {
        return ambient_invalid(__LINE__);
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    return !memcmp(projected + 0x68, p + 0x68, 12);
}

static int museum_pool_valid(const Ki2MuseumEffects *f, const Ki2SceneryProps *s) {
    if (f->destruction.left_limit != 260) {
        return 1;
    }
    for (unsigned i = 2; i < 40; ++i) {
        if (i < 5 ? (s->actor[i][0] != 0x33 || s->actor[i][0x48]) : s->actor[i][0]) {
            return 0;
        }
    }
    return 1;
}

/* Spaceship v22 admits only its original two wreckage actors' contact/fall paths.
 * A retired actor3 slot can be reused by the existing weather/glow owners. */
static int spaceship_invalid(unsigned line, unsigned index) {
    fprintf(stderr, "KI2_FROZEN_STATE line=%u index=%u\n", line, index);
    return 0;
}

static int spaceship_prop_valid(const uint8_t *p, const uint8_t *base, unsigned i,
                                const Ki2SceneryPropAsset *a, const Ki2SceneryWeatherAsset *w,
                                const KiLayeredCamera *camera, const Ki2SpaceshipEffects *f) {
    if (i == 3 && p[0] != 35) {
        if (!f->impact.broken) {
            return spaceship_invalid(__LINE__, i);
        }
        return p[0] == 0x27 ? glow_child_valid(p, a, camera)
                            : weather_child_valid(p, a, w, 3, camera);
    }
    if (p[0] != 35 || p[0x56] != base[0x56]) {
        return spaceship_invalid(__LINE__, i);
    }
    unsigned broken = f->impact.broken, sequence = i == 4 && broken ? 125 : base[0x56],
             max_frame = 0;
    uint8_t expected[256], writable[256];
    memcpy(expected, base, 256);
    if (!ki2_scenery_prop_sequence_init(expected, a, sequence)) {
        return spaceship_invalid(__LINE__, i);
    }
    /* Original125 begins with frame1/duration3 and loops on frame31. The
     * newborn keeps the root PC/frame0; enumerate its first published PC to
     * obtain the loop bounds without admitting arbitrary unpublished PCs. */
    unsigned newborn = i == 4 && broken && !p[0x14] && !host_word(p + 0x18) &&
                       host_word(p + 0x20) == host_word(expected + 0x20);
    if (!ki2_scenery_prop_script_info(
            a, sequence, newborn ? host_word(expected + 0x20) + 2 : host_word(p + 0x20), writable,
            &max_frame) ||
        (!newborn && (!p[0x14] || p[0x14] > max_frame)) || host_word(p + 0x18) > 65535 ||
        memcmp(p + 0x34, expected + 0x34, 2)) {
        return spaceship_invalid(__LINE__, i);
    }
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = writable[j] || (j >= 0x14 && j < 0x1d) || (j >= 0x20 && j < 0x24) ||
                      (j >= 0x2c && j < 0x2e) || (j >= 0x34 && j < 0x36) ||
                      (j >= 0x68 && j < 0x74) || (j >= 0x8a && j < 0x8c) || j == 0x95;
        if (i == 3 && broken) {
            mutable |= (j >= 12 && j < 20) || (j >= 0x3c && j < 0x40);
        }
        if (i == 4) {
            mutable |= (j >= 4 && j < 8) || (j >= 12 && j < 16) || j == 0x44 || j == 0x45 ||
                       j == 0xa0 || j == 0xe0 || (j >= 0xe4 && j < 0xe6) || j == 0xe7 || j == 0xf8;
        }
        if (!mutable && p[j] != base[j]) {
            fprintf(stderr, "KI2_FROZEN_STATE field=%x got=%u expected=%u\n", j, p[j], base[j]);
            return spaceship_invalid(__LINE__, i);
        }
    }
    if (p[0x95]) {
        return spaceship_invalid(__LINE__, i);
    }
    if (i == 3 && broken) {
        int reached = 0;
        for (unsigned n = 0; n <= 71; ++n) {
            if (host_word(p + 12) == host_word(base + 12) - 20 * n * (n + 1) &&
                host_word(p + 16) == (uint32_t)(-40 * (int)n) &&
                host_word(p + 0x3c) == (n ? 40u : host_word(base + 0x3c))) {
                reached = 1;
            }
        }
        if (!reached) {
            return spaceship_invalid(__LINE__, i);
        }
    }
    if (i == 4) {
        if ((broken && p[0xa0] != 10) || p[0xa0] > (broken ? 10 : 9) ||
            p[0xe0] != (broken ? 0 : 7) || p[0x44] > 1 || p[0x45] > 40 || p[0xf8] > 29 ||
            p[0xe7] > 3) {
            return spaceship_invalid(__LINE__, i);
        }
        unsigned impulse = p[0xe4] | p[0xe5] << 8;
        if (p[0xa0] ? (impulse != 256 && impulse != 65280)
                    : (impulse || p[0x44] || p[0x45] || p[0xf8] || p[0xe7])) {
            return spaceship_invalid(__LINE__, i);
        }
        for (unsigned j = 4; j <= 12; j += 8) {
            if (host_word(p + j) != host_word(base + j) &&
                host_word(p + j) != (host_word(base + j) ^ 512u)) {
                return spaceship_invalid(__LINE__, i);
            }
        }
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    return !memcmp(projected + 0x68, p + 0x68, 12);
}

static int jungle_child_valid(const uint8_t *p, const Ki2SceneryPropAsset *a,
                              const Ki2SceneryDebrisAsset *d, const KiLayeredCamera *camera) {
    if (p[0] != 0x29 || p[0x63] < 1 || p[0x63] > 3) {
        return ambient_invalid(__LINE__);
    }
    Ki2SceneryProps seed;
    if (!d || !ki2_scenery_props_reset(&seed, a, 1) ||
        !ki2_scenery_debris_spawn(&seed, a, d, 6, 0x88007d80, p[0x63], 16384, 0, 0xc800c8,
                                  weather_validation_random, NULL)) {
        return ambient_invalid(__LINE__);
    }
    const uint8_t *base = seed.actor[seed.count];
    uint8_t writable[256] = {0};
    unsigned max_frame = 0, matched = 0, newborn = 0;
    for (unsigned sequence = 80; sequence <= 82; ++sequence) {
        uint8_t expected[256];
        memcpy(expected, base, 256);
        if (!ki2_scenery_prop_sequence_init(expected, a, sequence) ||
            memcmp(expected + 0x34, p + 0x34, 2)) {
            continue;
        }
        newborn =
            !p[0x14] && !host_word(p + 0x18) && host_word(p + 0x20) == host_word(expected + 0x20);
        if (ki2_scenery_prop_script_info(
                a, sequence, newborn ? host_word(expected + 0x20) + 2 : host_word(p + 0x20),
                writable, &max_frame)) {
            matched = 1;
        }
    }
    if (!matched || (!newborn && (!p[0x14] || p[0x14] > max_frame)) ||
        host_word(p + 0x18) > 65535) {
        return ambient_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 256; ++j) {
        int mutable = writable[j] || (j >= 4 && j < 0x1d) || (j >= 0x20 && j < 0x25) ||
                      (j >= 0x2c && j < 0x2e) || (j >= 0x34 && j < 0x3c) ||
                      (j >= 0x58 && j < 0x5c) || (j >= 0x68 && j < 0x74) ||
                      (j >= 0x7c && j < 0x7e) || (j >= 0x80 && j < 0x82) ||
                      (j >= 0x84 && j < 0x86) || (j >= 0x8a && j < 0x8c) || (j >= 0x98 && j < 0x9c);
        if (!mutable && p[j] != base[j]) {
            return ambient_invalid(__LINE__);
        }
    }
    for (unsigned j = 0; j < 3; ++j) {
        int32_t coordinate;
        uint32_t bits = host_word(p + 4 + j * 4);
        memcpy(&coordinate, &bits, 4);
        if (coordinate < (j == 2 ? 0 : -262144) || coordinate > 524288) {
            return ambient_invalid(__LINE__);
        }
    }
    int32_t velocity;
    uint32_t bits = host_word(p + 16);
    memcpy(&velocity, &bits, 4);
    unsigned x = p[0x58] | p[0x59] << 8, y = p[0x5a] | p[0x5b] << 8;
    uint32_t shrink = host_word(p + 0x38);
    if (velocity < -32768 || velocity > 32767 ||
        (!newborn && host_word(p + 0x98) != host_word(p + 12)) || !x || x != y || x > 4096 ||
        (x & 63) || (shrink && shrink != 0x00400040) || (p[0x24] != 2 && p[0x24] != 254) ||
        (host_word(p + 0x84) & 65535) > 543) {
        return ambient_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 2; ++j) {
        int heading = (int16_t)(p[0x7c + j * 4] | p[0x7d + j * 4] << 8);
        if (heading < -256 || heading > 256) {
            return ambient_invalid(__LINE__);
        }
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, camera);
    return !memcmp(projected + 0x68, p + 0x68, 12);
}

static int jungle_pool_valid(unsigned count, const Ki2SceneryProps *s) {
    static const uint8_t initial[3] = {2, 1, 3};
    unsigned actual = 0;
    for (unsigned i = 5; i <= 7; ++i) {
        unsigned damage = s->actor[i][0x56];
        if (s->actor[i][0] != 40 || damage < initial[i - 5] || damage > 5) {
            return 0;
        }
        actual += damage - initial[i - 5];
    }
    if (actual != count) {
        return 0;
    }
    unsigned children[4] = {0};
    for (unsigned i = 12; i < 40; ++i) {
        if (s->actor[i][0] == 0x29) {
            unsigned subtype = s->actor[i][0x63];
            if (subtype < 1 || subtype > 3 || ++children[subtype] > count) {
                return 0;
            }
        }
    }
    return 1;
}

/* One ambient KI2 stage being checked. The stage flags follow from the stage;
 * the counts gather across the props. */
typedef struct {
    const Ki2SceneryProps *s, *initial;
    const Ki2SceneryPropAsset *a;
    const Ki2SceneryWeatherAsset *w;
    const Ki2SceneryDebrisAsset *d;
    const Ki2SpaceshipEffects *spaceship;
    const KiLayeredCamera *camera;
    unsigned slot, weather;
    bool glows, stone, street, museum, jungle;
    unsigned fragments, body_fragments[5], body_damage, sign_fragments[4], sign_damage;
} AmbientCheck;

/* A Street prop spawned after the stage started: a broken body's or sign's
 * fragment, the emitter's weather, or nothing. */
static int ambient_street_child_valid(AmbientCheck *k, const uint8_t *p) {
    unsigned group = host_word(p + 0x34) & 65535, body = group >= 6 && group <= 8;
    if (group >= 19 && group <= 21 && p[0] == 0x29) {
        if (!street_fragment_valid(p, k->a, k->d, k->camera, 2) ||
            ++k->sign_fragments[p[0x63]] > k->sign_damage) {
            return ambient_invalid(__LINE__);
        }
    } else if (body && p[0] == 0x29) {
        if (!street_fragment_valid(p, k->a, k->d, k->camera, 1) ||
            ++k->body_fragments[p[0x63]] > k->body_damage) {
            return ambient_invalid(__LINE__);
        }
    } else {
        if (k->s->actor[2][0] != 0x24 && p[0]) {
            return ambient_invalid(__LINE__);
        }
        if (p[0] == 0x29) {
            if (!street_fragment_valid(p, k->a, k->d, k->camera, 0) ||
                (k->fragments & (1u << p[0x63]))) {
                return ambient_invalid(__LINE__);
            }
            k->fragments |= 1u << p[0x63];
        } else if (!weather_child_valid(p, k->a, k->w, 15, k->camera)) {
            return ambient_invalid(__LINE__);
        }
    }
    return 1;
}

/* Whether byte j of a stage prop may differ from its starting value. */
static int ambient_field_mutable(const AmbientCheck *k, const uint8_t *base, unsigned j,
                                 const uint8_t writable[256], bool hanging, bool scripted) {
    unsigned kind = base[0];
    int mutable = writable[j] || j == 0x14 || (j >= 0x34 && j < 0x36) || (j >= 0x68 && j < 0x74);
    if (k->stone && kind == 0x2d) {
        mutable |= j == 0x56 || j == 0x44 || j == 0x45;
    }
    if (k->street && kind == 0x2b) {
        mutable |= j == 0x44 || j == 0x45 || j == 0xe0;
    }
    if (hanging) {
        mutable |= (j >= 4 && j < 8) || (j >= 12 && j < 16) || j == 0x44 || j == 0x45 ||
                   j == 0xe4 || j == 0xe5 || j == 0xe7 || j == 0xf8;
    }
    if (scripted) {
        mutable |= (j >= 0x18 && j < 0x1d) || (j >= 0x20 && j < 0x24) || (j >= 0x2c && j < 0x2e) ||
                   j == 0x8a || j == 0x8b || j == 0x95;
    }
    if (k->museum && kind == 0x33) {
        mutable |= (j >= 4 && j < 8) || (j >= 12 && j < 16) || (j >= 0x58 && j < 0x5c) ||
                   j == 0x48 || j == 0x44 || j == 0x45;
    }
    if (kind == 0x22) {
        mutable |= (j >= 0x38 && j < 0x3a) || (j >= 0x42 && j < 0x44) || (j >= 0x5a && j < 0x5c) ||
                   j == 0x8e || j == 0x97;
    }
    if (kind == 0x2c) {
        mutable |= (j >= 0x38 && j < 0x3c) || j == 0xda || j == 0xdb ||
                   (k->street && (j == 0x44 || j == 0x45));
    }
    if (base[0x56] == 91) {
        mutable |= j == 0x99;
    }
    return mutable;
}

/* A Museum statue moves only while it has taken damage, within its range. */
static int ambient_museum_valid(const uint8_t *p, const uint8_t *base) {
    if (p[0x44] > 1 || p[0x45] > 40 ||
        host_word(p + 0x58) != (p[0x48] ? 0x10001 : host_word(base + 0x58))) {
        return ambient_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 2; ++j) {
        unsigned offset = j ? 12 : 4;
        int32_t original, current;
        uint32_t bits = host_word(base + offset);
        memcpy(&original, &bits, 4);
        bits = host_word(p + offset);
        memcpy(&current, &bits, 4);
        int64_t delta = (int64_t)current - original;
        if (p[0x48] ? (j ? (delta < 0 || delta > 5 * 15 * 256)
                         : (delta < -5 * 32 * 256 || delta > 5 * 31 * 256))
                    : delta != 0) {
            return ambient_invalid(__LINE__);
        }
    }
    return 1;
}

/* The pose a stage prop takes: its group and frame for its kind. */
static int ambient_pose_valid(const AmbientCheck *k, const uint8_t *p, const uint8_t *base,
                              bool scripted) {
    unsigned kind = base[0];
    uint8_t expected[256];
    memcpy(expected, base, 256);
    if (scripted) {
        if (!ki2_scenery_prop_sequence_init(expected, k->a, base[0x56])) {
            return ambient_invalid(__LINE__);
        }
        if ((kind == 0x23 || kind == 0x26) && base[0xe1]) {
            expected[0x34] = base[0xe1];
            expected[0x35] = 0;
        }
    } else {
        expected[0x34] = kind == 0x28 ? 5 : kind == 0x2d ? 1 : base[0x56];
        expected[0x35] = 0;
    }
    if (memcmp(p + 0x34, expected + 0x34, 2)) {
        return ambient_invalid(__LINE__);
    }
    if (k->stone && kind == 0x2d) {
        if (p[0x56] < 1 || p[0x56] > 6 || p[0x14] != p[0x56] || p[0x44] > 1 || p[0x45] > 40) {
            return ambient_invalid(__LINE__);
        }
    } else if (k->street && kind == 0x2b) {
        unsigned frame = p[0x14];
        if (frame != 0 && frame != 2 && frame != 3) {
            return ambient_invalid(__LINE__);
        }
        if ((!base[0xe0] && frame) || p[0xe0] != (frame == 3 ? 0 : base[0xe0]) || p[0x44] > 1 ||
            p[0x45] > 40) {
            return ambient_invalid(__LINE__);
        }
        if (!frame && (p[0x44] || p[0x45])) {
            return ambient_invalid(__LINE__);
        }
        if (frame == 3 && p[0x45] != 40) {
            return ambient_invalid(__LINE__);
        }
    } else if (!scripted && kind != 0x2c && p[0x14] != (kind == 0x2b ? 0 : base[0x56])) {
        return ambient_invalid(__LINE__);
    }
    return 1;
}

/* The Jungle's hanging prop swings and sheds particles after a hit. */
static int ambient_hanging_valid(const uint8_t *p, const uint8_t *base) {
    unsigned impulse = p[0xe4] | p[0xe5] << 8;
    if (p[0x44] > 1 || p[0x45] > 40 || p[0xf8] > 29 || p[0xe7] > 3 ||
        p[0xe7] != (p[0xf8] > 26 ? p[0xf8] - 26 : 0)) {
        return ambient_invalid(__LINE__);
    }
    if (impulse != 0 && impulse != 256 && impulse != 65280) {
        return ambient_invalid(__LINE__);
    }
    if (!impulse && (p[0x44] || p[0x45] || p[0xf8] || p[0xe7])) {
        return ambient_invalid(__LINE__);
    }
    if (p[0xf8] && p[0x45] != p[0xf8] + 11) {
        return ambient_invalid(__LINE__);
    }
    uint32_t dx = host_word(p + 4) ^ host_word(base + 4),
             dy = host_word(p + 12) ^ host_word(base + 12);
    if ((dx && dx != 256) || dx != dy) {
        return ambient_invalid(__LINE__);
    }
    return 1;
}

/* A prop the stage started with: only the fields its kind changes may differ. */
static int ambient_prop_valid(const AmbientCheck *k, const uint8_t *p, const uint8_t *base) {
    unsigned kind = base[0];
    uint8_t writable[256] = {0};
    unsigned max_frame = 0;
    bool hanging = k->jungle && kind == 35 && base[0x56] == 84;
    bool scripted = kind == 0x22 || kind == 0x23 || kind == 0x26 || kind == 0x33;
    if (scripted && !ki2_scenery_prop_script_info(k->a, base[0x56], host_word(p + 0x20), writable,
                                                  &max_frame)) {
        return ambient_invalid(__LINE__);
    }
    for (unsigned j = 0; j < 256; ++j) {
        if (!ambient_field_mutable(k, base, j, writable, hanging, scripted) && p[j] != base[j]) {
            return ambient_invalid(__LINE__);
        }
    }
    if (k->museum && kind == 0x33 && !ambient_museum_valid(p, base)) {
        return 0;
    }
    if (kind == 0x22) {
        unsigned scale = p[0x5a] | p[0x5b] << 8;
        if (scale < 4096 || scale >= 12288 || p[0x8e] != 9 || p[0x97] > 62) {
            return ambient_invalid(__LINE__);
        }
    }
    if (kind == 0x2c && ((host_word(p + 0xda) & 65535) > 4096 || !p[0x14] || p[0x14] > 17 ||
                         (k->street && (p[0x44] > 1 || p[0x45] > 40)))) {
        return ambient_invalid(__LINE__);
    }
    if (scripted && (!p[0x14] || p[0x14] > (base[0x56] == 88 ? 20 : max_frame))) {
        return ambient_invalid(__LINE__);
    }
    if (!ambient_pose_valid(k, p, base, scripted)) {
        return 0;
    }
    if (p[0x94] != 0 && p[0x94] != 4 && p[0x94] != 6 && p[0x94] != 96 && p[0x94] != 144) {
        return ambient_invalid(__LINE__);
    }
    if (hanging) {
        if (!ambient_hanging_valid(p, base)) {
            return 0;
        }
    } else if (p[0xe7] || p[0xf8]) {
        return ambient_invalid(__LINE__);
    }
    if (p[0x95] > 1) {
        return ambient_invalid(__LINE__);
    }
    uint8_t projected[256];
    memcpy(projected, p, 256);
    ki2_scenery_prop_project(projected, k->camera);
    if (memcmp(projected + 0x68, p + 0x68, 12)) {
        return ambient_invalid(__LINE__);
    }
    return 1;
}

/* Prop slot i: a spawned child, a stage-specific prop, or one the stage started with. */
static int ambient_actor_valid(AmbientCheck *k, unsigned i) {
    const Ki2SceneryProps *s = k->s;
    const uint8_t *p = s->actor[i], *base = k->initial->actor[i];
    unsigned kind = base[0];
    uint8_t restored[256];
    if (k->jungle && i >= s->count && p[0] == 0x29) {
        return jungle_child_valid(p, k->a, k->d, k->camera) ? 1 : ambient_invalid(__LINE__);
    }
    if (k->jungle && kind == 40) {
        if (p[0x56] < base[0x56] || p[0x56] > 5 || p[0x14] != p[0x56] || p[0x44] > 1 ||
            p[0x45] > 40) {
            return ambient_invalid(__LINE__);
        }
        memcpy(restored, p, 256);
        restored[0x56] = restored[0x14] = base[0x56];
        restored[0x44] = base[0x44];
        restored[0x45] = base[0x45];
        p = restored;
    }
    if (k->spaceship && (i == 3 || i == 4)) {
        return spaceship_prop_valid(p, base, i, k->a, k->w, k->camera, k->spaceship)
                   ? 1
                   : ambient_invalid(__LINE__);
    }
    if (k->museum && i >= 2) {
        if (p[0] == 0x29) {
            return museum_child_valid(p, k->a, k->d, k->camera) ? 1 : ambient_invalid(__LINE__);
        }
        if (!p[0]) {
            uint8_t zero[256] = {0};
            return memcmp(p, zero, 256) ? ambient_invalid(__LINE__) : 1;
        }
        if (i >= s->count || p[0] != 0x33 || p[0x48] > 32) {
            return ambient_invalid(__LINE__);
        }
    }
    if (k->street && (i == 9 || i == 10)) {
        return street_sign_valid(p, base, s, k->a, k->camera, i) ? 1 : ambient_invalid(__LINE__);
    }
    if (k->street && i == 2 && p[0] == 0x24) {
        if (!street_emitter_restore(restored, p, base, k->camera)) {
            return ambient_invalid(__LINE__);
        }
        p = restored;
    }
    if (k->street && i >= s->count) {
        return ambient_street_child_valid(k, p);
    }
    if (k->stone && i >= s->count) {
        if (!(stone_body_actor(p) ? stone_body_child_profile(p, k->a, k->d, k->camera, 0) ||
                                        stone_body_child_profile(p, k->a, k->d, k->camera, 1)
                                  : stone_child_valid(p, k->a, k->d, k->camera))) {
            fprintf(stderr, "KI2_STONE_CHILD index=%u actor=", i);
            for (unsigned j = 0; j < 256; ++j) {
                fprintf(stderr, "%02x", p[j]);
            }
            fprintf(stderr, "\n");
            return ambient_invalid(__LINE__);
        }
        return 1;
    }
    if (k->weather && i >= s->count) {
        if (k->glows && p[0] == 0x27) {
            return glow_child_valid(p, k->a, k->camera) ? 1 : ambient_invalid(__LINE__);
        }
        return weather_child_valid(p, k->a, k->w, k->slot, k->camera) ? 1
                                                                      : ambient_invalid(__LINE__);
    }
    if (k->weather && kind == 0x24) {
        for (unsigned j = 0; j < 256; ++j) {
            if (j != 0x38 && j != 0x39 && p[j] != base[j]) {
                return ambient_invalid(__LINE__);
            }
        }
        return (p[0x38] | p[0x39] << 8) > 150 ? ambient_invalid(__LINE__) : 1;
    }
    if (i < 2 || i >= s->count || !ki2_prop_body(base)) {
        return memcmp(p, base, 256) ? ambient_invalid(__LINE__) : 1;
    }
    return ambient_prop_valid(k, p, base);
}

/* Saves or loads an ambient KI2 stage: camera, random state and props, then
 * checks every prop against what the stage could have done to it. */
static int ambient_codec(Ki2CastleFire *f, Ki2SceneryProps *s, const Ki2SceneryPropAsset *a,
                         unsigned index, const Ki2SceneryWeatherAsset *w,
                         const Ki2SceneryDebrisAsset *d, const Ki2SpaceshipEffects *spaceship,
                         uint8_t *out, const uint8_t *in) {
    unsigned slot = ki2_prop_slot(index);
    Ki2SceneryProps initial;
    if (!ki2_scenery_props_reset(&initial, a, slot)) {
        return ambient_invalid(__LINE__);
    }
    for (unsigned i = 0; i < 13; ++i) {
        if (in) {
            uint32_t bits = host_word(in + i * 4);
            memcpy(&f->camera.value[i], &bits, 4);
        } else {
            host_put(out + i * 4, (uint32_t)f->camera.value[i]);
        }
    }
    if (in) {
        f->random = host_word(in + 52);
        f->entropy = host_word(in + 56);
        memcpy(s->actor, in + 60, 10240);
        memcpy(s->order, in + 10300, 40);
        s->count = host_word(in + 10340);
        s->slot = host_word(in + 10344);
    }
    const int32_t *c = f->camera.value,
                  tail[] = {68608, 58368, 0, 3648, 0, 1966080, 524288, 524288, 0, 0, 0};
    int y = slot == KI2_STAGE_STREET ? 218112 : 221184;
    unsigned camera_limit = 784 * ki2_prop_divisor(slot);
    if (slot == KI2_STAGE_STREET) {
        camera_limit = 800 * 256;
    }
    if (c[0] < 0 || c[0] > (int)camera_limit || c[1] < y - 128 * 256 || c[1] > y + 127 * 256 ||
        memcmp(c + 2, tail, sizeof tail) || s->count != initial.count || s->slot != slot) {
        return ambient_invalid(__LINE__);
    }
    uint64_t seen = 0;
    for (unsigned i = 0; i < 40; ++i) {
        if (s->order[i] >= 40 || (seen & (1ull << s->order[i]))) {
            return ambient_invalid(__LINE__);
        }
        seen |= 1ull << s->order[i];
    }
    bool street = index == DESKTOP_STAGE_KI2_STREET;
    AmbientCheck check = {
        .s = s,
        .initial = &initial,
        .a = a,
        .w = w,
        .d = d,
        .spaceship = index == DESKTOP_STAGE_KI2_SPACESHIP ? spaceship : NULL,
        .camera = &f->camera,
        .slot = slot,
        .weather = ki2_weather_index(index),
        .glows = index == DESKTOP_STAGE_KI2_SPACESHIP,
        .stone = index == DESKTOP_STAGE_KI2_STONEHENGE,
        .street = street,
        .museum = index == DESKTOP_STAGE_KI2_MUSEUM,
        .jungle = index == DESKTOP_STAGE_KI2_JUNGLE,
        .sign_damage = street ? s->actor[9][0xa0] + s->actor[10][0xa0] : 0,
    };
    if (street) {
        for (unsigned i = 4; i <= 5; ++i) {
            unsigned frame = s->actor[i][0x14];
            if (frame != 0 && frame != 2 && frame != 3) {
                return ambient_invalid(__LINE__);
            }
            check.body_damage += frame ? frame - 1 : 0;
        }
    }
    for (unsigned i = 0; i < 40; ++i) {
        if (!ambient_actor_valid(&check, i)) {
            return 0;
        }
    }
    if (out) {
        host_put(out + 52, f->random);
        host_put(out + 56, f->entropy);
        memcpy(out + 60, s->actor, 10240);
        memcpy(out + 10300, s->order, 40);
        host_put(out + 10340, s->count);
        host_put(out + 10344, s->slot);
    }
    return 1;
}

/* Explicit tail, excluding C padding: 200 original triples, intensity,
 * 16-bit source clock, and the shared scenery RNG/host Count adapter. */
static void screen_weather_save(uint8_t *out) {
    for (unsigned i = 0; i < 200; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            host_put(out + (i * 3 + j) * 4, ki2_screen_weather.point[i][j]);
        }
    }
    host_put(out + 2400, ki2_screen_weather.intensity);
    host_put(out + 2404, ki2_weather_clock);
    host_put(out + 2408, ki2_fire.random);
    host_put(out + 2412, ki2_fire.entropy);
}

static int screen_weather_load(Ki2ScreenWeather *s, uint16_t *clock, uint32_t *rng,
                               uint32_t *entropy, const uint8_t *in) {
    if (host_word(in + 2400) > 200 || host_word(in + 2404) > 65535) {
        return 0;
    }
    for (unsigned i = 0; i < 200; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            s->point[i][j] = host_word(in + (i * 3 + j) * 4);
        }
        if ((s->point[i][0] >> 24) >= 235 || s->point[i][2]) {
            return 0;
        }
    }
    s->intensity = (uint8_t)host_word(in + 2400);
    *clock = (uint16_t)host_word(in + 2404);
    *rng = host_word(in + 2408);
    *entropy = host_word(in + 2412);
    return 1;
}

static int launch_codec(Ki2LaunchCamera *s, uint8_t *out, const uint8_t *in) {
    _Static_assert(sizeof(KiProjectedMotion) == 108, "Cinder profile owns27 scalar words");
    _Static_assert(sizeof(Ki2LaunchCamera) == KI2_LAUNCH_CAMERA_BYTES, "Launch tail size");
    for (unsigned i = 0; i < KI2_LAUNCH_CAMERA_BYTES / 4; ++i) {
        uint32_t w;
        if (in) {
            w = host_word(in + i * 4);
            memcpy((uint8_t *)s + i * 4, &w, 4);
        } else {
            memcpy(&w, (const uint8_t *)s + i * 4, 4);
            host_put(out + i * 4, w);
        }
    }
    if (s->initialized > 1 || s->ultra_active > 1) {
        return 0;
    }
    /* A legacy save may be re-saved before the first new reference tick. */
    if (!s->initialized) {
        Ki2LaunchCamera empty = {0};
        empty.ultra_active = s->ultra_active;
        return !memcmp(s, &empty, sizeof empty);
    }
    const KiProjectedMotion *m[2] = {&s->raised, &s->ground};
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned j = 0; j < 3; ++j) {
            if (!isfinite(m[p]->origin[j]) || fabsf(m[p]->origin[j]) > 1024.0f) {
                return 0;
            }
        }
        for (unsigned j = 0; j < 13; ++j) {
            if (llabs(m[p]->camera.value[j]) > 536805376) {
                return 0;
            }
        }
        if (m[p]->yaw_base != 205887 || m[p]->pitch_base || m[p]->heading < 0 ||
            m[p]->heading >= 360 || (m[p]->heading_bias != 0 && m[p]->heading_bias != 180) ||
            m[p]->height_rate != 60 || m[p]->sky_phase || m[p]->wobble_phase < 0 ||
            m[p]->wobble_phase >= 128 || m[p]->saved_count != 31 || m[p]->camera.value[3] < 0 ||
            m[p]->pitch_delta < 0 || m[p]->pitch_delta > 83067 ||
            llabs(m[p]->yaw_delta) > 536805376 || llabs(m[p]->yaw_velocity) > 536805376) {
            return 0;
        }
    }
    for (unsigned j = 0; j < 3; ++j) {
        if (llabs(s->applied[j]) > 8388608 || llabs(s->desired[j]) > 8388608) {
            return 0;
        }
    }
    return 1;
}

/* A KI2 state is a 64-byte header, the core game, the stage frame and what the
 * stage owns. Each stage writes one version, and only that version loads. */
enum {
    KI2_STATE_MAGIC = 0x5653324b,
    KI2_STATE_HEADER_BYTES = 64,
    KI2_STATE_MUSEUM = 20,
    KI2_STATE_CASTLE = 21,
    KI2_STATE_STONEHENGE = 27,
    KI2_STATE_STREET = 28,
    KI2_STATE_SCREEN_WEATHER = 29,
    KI2_STATE_JUNGLE = 30,
    KI2_STATE_BRIDGE = 33,
    KI2_STATE_PROJECTED = 34
};

static unsigned ki2_state_version(unsigned index) {
    if (index >= DESKTOP_STAGE_FIRST_KI2_PROJECTED) {
        return KI2_STATE_PROJECTED;
    }
    switch (index) {
    case DESKTOP_STAGE_KI2_JUNGLE:
        return KI2_STATE_JUNGLE;
    case DESKTOP_STAGE_KI2_SPACESHIP:
    case DESKTOP_STAGE_KI2_SHIP:
        return KI2_STATE_SCREEN_WEATHER;
    case DESKTOP_STAGE_KI2_BRIDGE:
        return KI2_STATE_BRIDGE;
    case DESKTOP_STAGE_KI2_CASTLE:
        return KI2_STATE_CASTLE;
    case DESKTOP_STAGE_KI2_STONEHENGE:
        return KI2_STATE_STONEHENGE;
    case DESKTOP_STAGE_KI2_STREET:
        return KI2_STATE_STREET;
    case DESKTOP_STAGE_KI2_MUSEUM:
        return KI2_STATE_MUSEUM;
    default:
        return 0;
    }
}

static int ki2_state_has_launch(unsigned index) {
    return index >= DESKTOP_STAGE_FIRST_KI2_PROJECTED || index == DESKTOP_STAGE_KI2_BRIDGE;
}

/* Bytes after the stage frame. */
static size_t ki2_state_extra(unsigned index) {
    size_t extra = index >= DESKTOP_STAGE_FIRST_KI2_PROJECTED
                       ? ki2_projected_scene_state_size() + 20
                   : index == DESKTOP_STAGE_KI2_BRIDGE
                       ? KI2_BRIDGE_STATE_BYTES
                       : ki2_current_prop_bytes(index) + sizeof ki2_unlayered_frame +
                             ki2_weather_owned_bytes(index);
    if (ki2_state_has_launch(index)) {
        extra += KI2_LAUNCH_CAMERA_BYTES;
    }
    return extra;
}

static int ki2_state_scenery_save(uint8_t *body) {
    if (ki_stage_is_ki2_projected()) {
        if (ki2_projected_scene_save(&ki2_projected_scene, &ki2_projected_asset, body,
                                     ki2_projected_scene_state_size()) !=
            ki2_projected_scene_state_size()) {
            return 0;
        }
        for (unsigned i = 0; i < 2; ++i) {
            host_put(body + ki2_projected_scene_state_size() + i * 4,
                     (uint32_t)ki2_frame_guard[i].following |
                         (ki2_frame_guard[i].valid ? 65536u : 0));
        }
        for (unsigned i = 0; i < 3; ++i) {
            host_put(body + ki2_projected_scene_state_size() + 8 + i * 4,
                     (uint32_t)ki2_wall_prefix[i]);
        }
        return 1;
    }
    if (ki2_has_fire()) {
        if (!fire_codec(&ki2_fire, body, NULL)) {
            fprintf(stderr, "KI2_FIRE_STATE rejected save\n");
            return 0;
        }
        return props_codec(&ki2_props, &ki2_prop_asset, &ki2_fire.camera, &ki2_debris_asset,
                           body + KI2_FIRE_STATE_BYTES, NULL);
    }
    if (ki2_has_ship()) {
        return ship_codec(&ki2_fire.camera, &ki2_ship_phase, &ki2_props, &ki2_prop_asset, 1, body,
                          NULL);
    }
    if (ki2_ambient_index(selected)) {
        return ambient_codec(&ki2_fire, &ki2_props, &ki2_prop_asset, selected, &ki2_weather_asset,
                             &ki2_debris_asset, &ki2_spaceship, body, NULL);
    }
    return bridge_codec(&ki2_bridge, body, NULL);
}

static int ki2_state_effects_save(const KiGame *g, uint8_t *body) {
    if (ki2_reaction_index(selected)) {
        Ki2ReactionContactInput in[2];
        ki2_contact_input(g, in);
        if (!ki2_reaction_contact_save(&ki2_reaction_contact, in,
                                       body + (selected == DESKTOP_STAGE_KI2_STONEHENGE
                                                   ? ki2_live_prop_bytes(selected)
                                                   : ki2_prop_owned_bytes(selected)))) {
            return 0;
        }
    }
    if (selected == DESKTOP_STAGE_KI2_CASTLE &&
        (!ki2_castle_effects_codec(&ki2_castle,
                                   body + KI2_FIRE_STATE_BYTES + KI2_PROP_STATE_BYTES +
                                       KI2_REACTION_CONTACT_BYTES,
                                   NULL) ||
         !castle_pool_valid(&ki2_castle, &ki2_props))) {
        return 0;
    }
    if (selected == DESKTOP_STAGE_KI2_MUSEUM &&
        (!ki2_museum_effects_codec(
             &ki2_museum, body + KI2_AMBIENT_STATE_BYTES + KI2_REACTION_CONTACT_BYTES, NULL) ||
         !museum_pool_valid(&ki2_museum, &ki2_props))) {
        return 0;
    }
    if (selected == DESKTOP_STAGE_KI2_JUNGLE) {
        uint8_t *q = body + KI2_AMBIENT_STATE_BYTES + KI2_REACTION_CONTACT_BYTES;
        if (!jungle_pool_valid(ki2_jungle_broken, &ki2_props)) {
            return 0;
        }
        memset(q, 0, 4);
        q[0] = ki2_jungle_broken;
        if (!jungle_particles_codec(&ki2_fire.particles, 1, q + 4, NULL)) {
            return 0;
        }
    }
    if (selected == DESKTOP_STAGE_KI2_SPACESHIP &&
        !ki2_spaceship_effects_codec(
            &ki2_spaceship, body + KI2_AMBIENT_STATE_BYTES + KI2_REACTION_CONTACT_BYTES, NULL)) {
        return 0;
    }
    if (selected == DESKTOP_STAGE_KI2_STONEHENGE) {
        if (!stone_bodies_valid(&ki2_props, ki2_stone_broken)) {
            return 0;
        }
        uint8_t *q = body + ki2_live_prop_bytes(selected) + KI2_REACTION_CONTACT_BYTES;
        memset(q, 0, 4);
        q[0] = ki2_stone_broken;
        if (!stone_particles_codec(&ki2_fire.particles, body + KI2_AMBIENT_STATE_BYTES, NULL)) {
            return 0;
        }
    }
    return 1;
}

static int ki2_state_tail_save(uint8_t *body, uint8_t *end) {
    if (ki2_has_props()) {
        memcpy(body + ki2_current_prop_bytes(selected), ki2_unlayered_frame,
               sizeof ki2_unlayered_frame);
    }
    if (ki2_screen_weather_index(selected)) {
        screen_weather_save(end - ki2_weather_owned_bytes(selected));
    }
    if (selected == DESKTOP_STAGE_KI2_JUNGLE) {
        if (!jungle_ground_birth_valid(&ki2_fire.particles, ki2_ground_birth)) {
            return 0;
        }
        uint8_t *q = end - KI2_GROUND_STATE_BYTES;
        q[0] = ki2_ground_counter;
        memcpy(q + 1, ki2_ground_birth, 25);
        q[26] = q[27] = 0;
    }
    return !ki2_state_has_launch(selected) ||
           launch_codec(&ki2_launch, end - KI2_LAUNCH_CAMERA_BYTES, NULL);
}

size_t ki_stage_save(const KiGame *g, void *out, size_t capacity) {
    if (!ki_stage_is_ki2()) {
        return ki_game_save(g, out, capacity);
    }
    ki_stage_tick(g);
    if (ki_stage_is_ki2_projected() && (!ki2_composed || ki2_composed_tick != ki2_tick)) {
        return 0;
    }
    size_t core = ki_game_save(g, NULL, 0), extra = ki2_state_extra(selected),
           total = KI2_STATE_HEADER_BYTES + core + sizeof ki2_frame + extra;
    if (!out) {
        return total;
    }
    if (capacity < total) {
        return 0;
    }
    uint8_t *p = out;
    memset(p, 0, KI2_STATE_HEADER_BYTES);
    const uint32_t fields[] = {KI2_STATE_MAGIC,
                               ki2_state_version(selected),
                               (uint32_t)core,
                               (uint32_t)total,
                               selected,
                               ki2_tick,
                               ki2_state.draw_counter,
                               ki2_state.animation_kind,
                               ki2_state.mode3,
                               ki2_state.mode4,
                               ki2_state.animation_phase,
                               host_hash(ki2_frame, sizeof ki2_frame)};
    for (unsigned i = 0; i < 12; ++i) {
        host_put(p + i * 4, fields[i]);
    }
    if (ki_game_save(g, p + KI2_STATE_HEADER_BYTES, core) != core) {
        return 0;
    }
    uint8_t *body = p + KI2_STATE_HEADER_BYTES + core + sizeof ki2_frame;
    memcpy(body - sizeof ki2_frame, ki2_frame, sizeof ki2_frame);
    if (!ki2_state_scenery_save(body) || !ki2_state_effects_save(g, body) ||
        !ki2_state_tail_save(body, p + total)) {
        return 0;
    }
    host_put(p + 44, host_hash(body - sizeof ki2_frame, sizeof ki2_frame + extra));
    host_put(p + 48, host_hash(p, 48));
    host_put(p + 52, (uint32_t)extra);
    return total;
}

/* Everything a KI2 state holds beside the core game, checked before any of it
 * replaces the running stage. */
typedef struct {
    unsigned index;
    size_t core, extra;
    const uint8_t *body;
    Ki2LaunchCamera launch;
    Ki2ScreenWeather weather;
    uint16_t weather_clock;
    uint32_t weather_rng, weather_entropy;
    uint8_t ground_counter, ground_birth[25];
    Ki2LayeredStage bridge;
    Ki2CastleEffects castle;
    uint8_t jungle_broken, stone_broken;
    Ki2SpaceshipEffects spaceship;
    Ki2MuseumEffects museum;
    Ki2CastleFire fire;
    Ki2SceneryProps props;
    uint32_t ship_phase;
    Ki2ProjectedFrameGuard frame_guard[2];
    Ki2ReactionContact contact;
} Ki2LoadedState;

static int ki2_state_header_load(Ki2LoadedState *s, const uint8_t *p, size_t n) {
    if (n < KI2_STATE_HEADER_BYTES || host_word(p + 12) != n) {
        return 0;
    }
    s->index = host_word(p + 16);
    s->core = host_word(p + 8);
    if (s->index < DESKTOP_STAGE_FIRST_KI2 || s->index >= ki_stage_count() ||
        host_word(p + 4) != ki2_state_version(s->index)) {
        return 0;
    }
    s->extra = ki2_state_extra(s->index);
    if (ki2_state_has_launch(s->index) &&
        (n < KI2_LAUNCH_CAMERA_BYTES ||
         !launch_codec(&s->launch, NULL, p + n - KI2_LAUNCH_CAMERA_BYTES))) {
        return 0;
    }
    if (s->core + KI2_STATE_HEADER_BYTES + sizeof ki2_frame + s->extra != n ||
        host_word(p + 52) != s->extra) {
        return 0;
    }
    if (host_word(p + 48) != host_hash(p, 48)) {
        return 0;
    }
    for (unsigned i = 56; i < KI2_STATE_HEADER_BYTES; ++i) {
        if (p[i]) {
            return 0;
        }
    }
    if (host_word(p + 28) > 2 || host_word(p + 32) > 1 || host_word(p + 36) > 1 ||
        host_word(p + 40) > 195) {
        return 0;
    }
    if (host_hash(p + KI2_STATE_HEADER_BYTES + s->core, sizeof ki2_frame + s->extra) !=
        host_word(p + 44)) {
        return 0;
    }
    s->body = p + KI2_STATE_HEADER_BYTES + s->core + sizeof ki2_frame;
    return 1;
}

static int ki2_state_weather_load(Ki2LoadedState *s, const uint8_t *p, size_t n) {
    s->weather_clock = (uint16_t)host_word(p + 20);
    if (!ki2_screen_weather_index(s->index)) {
        return 1;
    }
    unsigned ground = s->index == DESKTOP_STAGE_KI2_JUNGLE;
    if (!screen_weather_load(&s->weather, &s->weather_clock, &s->weather_rng, &s->weather_entropy,
                             p + n - ki2_weather_owned_bytes(s->index))) {
        return 0;
    }
    if (ground) {
        const uint8_t *q = p + n - KI2_GROUND_STATE_BYTES;
        if (q[26] || q[27]) {
            return 0;
        }
        s->ground_counter = q[0];
        memcpy(s->ground_birth, q + 1, 25);
    }
    return 1;
}

static int ki2_state_effects_load(Ki2LoadedState *s) {
    unsigned index = s->index;
    if (index == DESKTOP_STAGE_KI2_BRIDGE && !bridge_codec(&s->bridge, NULL, s->body)) {
        return 0;
    }
    if (index == DESKTOP_STAGE_KI2_CASTLE &&
        !ki2_castle_effects_codec(&s->castle, NULL,
                                  s->body + KI2_FIRE_STATE_BYTES + KI2_PROP_STATE_BYTES +
                                      KI2_REACTION_CONTACT_BYTES)) {
        return 0;
    }
    if (index == DESKTOP_STAGE_KI2_STONEHENGE) {
        const uint8_t *q = s->body + ki2_live_prop_bytes(index) + KI2_REACTION_CONTACT_BYTES;
        if (q[0] > 5 || q[1] || q[2] || q[3]) {
            return 0;
        }
        s->stone_broken = q[0];
    }
    if (index == DESKTOP_STAGE_KI2_JUNGLE) {
        const uint8_t *q = s->body + KI2_AMBIENT_STATE_BYTES + KI2_REACTION_CONTACT_BYTES;
        if (q[0] > 9 || q[1] || q[2] || q[3]) {
            return 0;
        }
        s->jungle_broken = q[0];
    }
    if (index == DESKTOP_STAGE_KI2_SPACESHIP &&
        !ki2_spaceship_effects_codec(
            &s->spaceship, NULL, s->body + KI2_AMBIENT_STATE_BYTES + KI2_REACTION_CONTACT_BYTES)) {
        return 0;
    }
    if (index == DESKTOP_STAGE_KI2_MUSEUM &&
        !ki2_museum_effects_codec(&s->museum, NULL,
                                  s->body + KI2_AMBIENT_STATE_BYTES + KI2_REACTION_CONTACT_BYTES)) {
        return 0;
    }
    if (index == DESKTOP_STAGE_KI2_CASTLE && !fire_codec(&s->fire, NULL, s->body)) {
        return 0;
    }
    return 1;
}

static int ki2_castle_props_load(Ki2LoadedState *s) {
    int count;
    uint8_t *content = ki_asset_load("/ki2/scenery-props.bin", &count);
    Ki2SceneryPropAsset asset;
    int dn = 0;
    uint8_t *dc = ki_asset_load("/ki2/scenery-debris.bin", &dn);
    Ki2SceneryDebrisAsset debris;
    int valid = ki2_scenery_debris_asset_open(&debris, dc, (size_t)dn) &&
                ki2_scenery_prop_asset_open(&asset, content, (size_t)count) &&
                props_codec(&s->props, &asset, &s->fire.camera, &debris, NULL,
                            s->body + KI2_FIRE_STATE_BYTES);
    if (valid) {
        valid = castle_pool_valid(&s->castle, &s->props);
    }
    free(dc);
    free(content);
    return valid;
}

static int ki2_ship_props_load(Ki2LoadedState *s) {
    int count;
    uint8_t *content = ki_asset_load("/ki2/scenery-props.bin", &count);
    Ki2SceneryPropAsset asset;
    int valid = ki2_scenery_prop_asset_open(&asset, content, (size_t)count) &&
                ship_codec(&s->fire.camera, &s->ship_phase, &s->props, &asset, 1, NULL, s->body);
    free(content);
    return valid;
}

static int ki2_ambient_props_load(Ki2LoadedState *s) {
    unsigned index = s->index, debris_used = index != DESKTOP_STAGE_KI2_SPACESHIP;
    int count;
    uint8_t *content = ki_asset_load("/ki2/scenery-props.bin", &count);
    Ki2SceneryPropAsset asset;
    int wn;
    uint8_t *wc = ki_asset_load("/ki2/scenery-weather.bin", &wn);
    Ki2SceneryWeatherAsset weather;
    int dn = 0;
    uint8_t *dc = debris_used ? ki_asset_load("/ki2/scenery-debris.bin", &dn) : NULL;
    Ki2SceneryDebrisAsset debris;
    int valid = (!debris_used || ki2_scenery_debris_asset_open(&debris, dc, (size_t)dn)) &&
                ki2_scenery_prop_asset_open(&asset, content, (size_t)count) &&
                ki2_scenery_weather_asset_open(&weather, wc, (size_t)wn) &&
                ambient_codec(&s->fire, &s->props, &asset, index, &weather, &debris, &s->spaceship,
                              NULL, s->body);
    if (valid && index == DESKTOP_STAGE_KI2_JUNGLE) {
        valid = jungle_pool_valid(s->jungle_broken, &s->props) &&
                jungle_particles_codec(&s->fire.particles, 1, NULL,
                                       s->body + ki2_live_prop_bytes(index));
    }
    if (valid && index == DESKTOP_STAGE_KI2_MUSEUM) {
        valid = museum_pool_valid(&s->museum, &s->props);
    }
    if (valid && index == DESKTOP_STAGE_KI2_STONEHENGE) {
        valid = stone_bodies_valid(&s->props, s->stone_broken) &&
                stone_particles_codec(&s->fire.particles, NULL, s->body + KI2_AMBIENT_STATE_BYTES);
    }
    free(dc);
    free(content);
    free(wc);
    return valid;
}

static int ki2_state_props_load(Ki2LoadedState *s) {
    if (s->index == DESKTOP_STAGE_KI2_CASTLE && !ki2_castle_props_load(s)) {
        return 0;
    }
    if (s->index == DESKTOP_STAGE_KI2_SHIP && !ki2_ship_props_load(s)) {
        return 0;
    }
    if (ki2_ambient_index(s->index) && !ki2_ambient_props_load(s)) {
        return 0;
    }
    if (s->index >= DESKTOP_STAGE_FIRST_KI2_PROJECTED) {
        for (unsigned i = 0; i < 2; ++i) {
            uint32_t value = host_word(s->body + ki2_projected_scene_state_size() + i * 4);
            if (value > 131071 || (!(value & 65536) && value)) {
                return 0;
            }
            s->frame_guard[i] = (Ki2ProjectedFrameGuard){(uint16_t)value, value >> 16};
        }
    }
    return 1;
}

static int ki2_state_contact_load(Ki2LoadedState *s, const KiGame *next) {
    Ki2ReactionContactInput contact_in[2];
    ki2_contact_input(next, contact_in);
    if (!ki2_reaction_index(s->index)) {
        ki2_reaction_contact_reset(&s->contact, contact_in);
        return 1;
    }
    return ki2_reaction_contact_load(&s->contact, contact_in,
                                     s->body + (s->index == DESKTOP_STAGE_KI2_STONEHENGE
                                                    ? ki2_live_prop_bytes(s->index)
                                                    : ki2_prop_owned_bytes(s->index)));
}

static int ki2_state_projected_load(const Ki2LoadedState *s, uint32_t tick) {
    Ki2ProjectedScene scene;
    if (!ki2_projected_scene_load(&scene, &ki2_projected_asset, s->body,
                                  ki2_projected_scene_state_size())) {
        return 0;
    }
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t initial = host_word(ki2_projected_asset.bundle + 0x1bd800 + i * 4),
                 value = host_word(s->body + ki2_projected_scene_state_size() + 8 + i * 4);
        if (i != 1 && value != initial) {
            return 0;
        }
        memcpy(&ki2_wall_prefix[i], &value, 4);
    }
    memcpy(ki2_frame_guard, s->frame_guard, sizeof s->frame_guard);
    ki2_projected_scene = scene;
    ki2_composed = 1;
    ki2_composed_tick = tick;
    return 1;
}

static void ki2_state_commit(const Ki2LoadedState *s, const uint8_t *frame) {
    unsigned index = s->index;
    ki2_launch = s->launch;
    if (index == DESKTOP_STAGE_KI2_BRIDGE) {
        ki2_bridge = s->bridge;
    }
    if (index == DESKTOP_STAGE_KI2_CASTLE) {
        ki2_castle = s->castle;
    }
    if (ki2_reaction_index(index)) {
        ki2_reaction_contact = s->contact;
    }
    if (index == DESKTOP_STAGE_KI2_STONEHENGE) {
        ki2_stone_broken = s->stone_broken;
    }
    if (index == DESKTOP_STAGE_KI2_JUNGLE) {
        ki2_jungle_broken = s->jungle_broken;
    }
    if (index == DESKTOP_STAGE_KI2_SPACESHIP) {
        ki2_spaceship = s->spaceship;
    }
    if (index == DESKTOP_STAGE_KI2_MUSEUM) {
        ki2_museum = s->museum;
    }
    if (index == DESKTOP_STAGE_KI2_SHIP) {
        ki2_ship_phase = s->ship_phase;
    }
    if (index == DESKTOP_STAGE_KI2_CASTLE || index == DESKTOP_STAGE_KI2_SHIP ||
        ki2_ambient_index(index)) {
        ki2_fire = s->fire;
        ki2_props = s->props;
    }
    memcpy(ki2_frame, frame, sizeof ki2_frame);
    if (ki2_has_props()) {
        memcpy(ki2_unlayered_frame, s->body + ki2_current_prop_bytes(index),
               sizeof ki2_unlayered_frame);
    }
    if (ki2_screen_weather_index(index)) {
        ki2_screen_weather = s->weather;
        ki2_weather_clock = s->weather_clock;
        if (index == DESKTOP_STAGE_KI2_JUNGLE) {
            ki2_ground_counter = s->ground_counter;
            memcpy(ki2_ground_birth, s->ground_birth, 25);
        }
        ki2_fire.random = s->weather_rng;
        ki2_fire.entropy = s->weather_entropy;
    }
}

/* Loads a state saved by this version only. */
int ki_stage_load(KiGame *g, const void *data, size_t n) {
    if (!data || n < 16) {
        return 0;
    }
    const uint8_t *p = data;
    if (host_word(p) != KI2_STATE_MAGIC) {
        return ki_game_load(g, data, n) && ki_stage_restore(g);
    }
    Ki2LoadedState s = {0};
    ki2_castle_effects_reset(&s.castle);
    ki2_museum_effects_reset(&s.museum);
    if (!ki2_state_header_load(&s, p, n) || !ki2_state_weather_load(&s, p, n) ||
        !ki2_state_effects_load(&s) || !ki2_state_props_load(&s)) {
        return 0;
    }
    KiGame next;
    /* KI2 stages run in the simulation as Mountain Temple. */
    if (!ki_game_load(&next, p + KI2_STATE_HEADER_BYTES, s.core) ||
        next.simulation.stage != KI1_STAGE_MOUNTAIN_TEMPLE ||
        next.simulation.tick != host_word(p + 20)) {
        return 0;
    }
    if (!ki2_state_contact_load(&s, &next)) {
        return 0;
    }
    if (s.index == DESKTOP_STAGE_KI2_JUNGLE &&
        !jungle_ground_birth_valid(&s.fire.particles, s.ground_birth)) {
        return 0;
    }
    if (ki2_screen_weather_index(s.index) && s.index != DESKTOP_STAGE_KI2_SHIP &&
        (s.fire.random != s.weather_rng || s.fire.entropy != s.weather_entropy)) {
        return 0;
    }
    ki_stage_select(s.index);
    if (s.index >= DESKTOP_STAGE_FIRST_KI2_PROJECTED &&
        !ki2_state_projected_load(&s, host_word(p + 20))) {
        return 0;
    }
    Ki2StageState state;
    ki2_stage_state_init(&state, ki2_mode);
    if (state.animation_kind != host_word(p + 28) || state.mode3 != host_word(p + 32) ||
        state.mode4 != host_word(p + 36)) {
        return 0;
    }
    unsigned cycle = state.mode4 ? 196 : state.animation_kind == 2 ? 98 : 100;
    if (host_word(p + 40) >= cycle) {
        return 0;
    }
    state.draw_counter = host_word(p + 24);
    state.animation_phase = host_word(p + 40);
    ki2_state = state;
    ki2_tick = host_word(p + 20);
    ki2_ready = 1;
    ki2_state_commit(&s, p + KI2_STATE_HEADER_BYTES + s.core);
    ki_stage_bind_physics(&next);
    *g = next;
    return 1;
}

static uint16_t average(unsigned a, unsigned b) {
    a = ((a >> 11) & 31) | ((a >> 1) & 992) | ((a & 62) << 9);
    b = ((b >> 11) & 31) | ((b >> 1) & 992) | ((b & 62) << 9);
    unsigned c = (((a + 0x421) & 0x7bde) + (b & 0x7bde)) >> 1;
    return ((c & 31) << 11) | ((c & 992) << 1) | ((c >> 9) & 62) | 1;
}

/* The shared colors of the rooftop and sky stages. */
static void load_projected_palette7(void) {
    int palette_bytes;
    uint8_t *palette_data = ki_asset_load("/stage7/palette.bin", &palette_bytes);
    assert(ki_projected_palette7_open(&projected_palette7_memory, palette_data, palette_bytes));
    free(palette_data);
}

/* The four sprites of the castle and Chicago rooftops. */
static void open_projected_sprites(void) {
    unsigned count = 0;
    for (unsigned i = 0; i < projected_draw.node_count; ++i) {
        const KiProjectedDrawNode *n = &projected_draw.node[i];
        if (n->kind == 1 && n->leaf_kind == 1) {
            assert(count < 4);
            assert(ki_projected_sprite_open(&projected_sprites7[count++], &projected_draw, i));
        }
    }
    assert(count == 4);
}

static void ki2_projected_select(void) {
    assert(ki2_projected_open(&ki2_projected_asset, bank, bytes,
                              selected - DESKTOP_STAGE_FIRST_KI2_PROJECTED + KI2_STAGE_DUNGEON));
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t value = host_word(bank + 0x1bd800 + i * 4);
        memcpy(&ki2_wall_prefix[i], &value, 4);
    }
    int count;
    uint8_t *constants = ki_asset_load("/ki2/projected-constants.bin", &count);
    assert(ki2_projected_constants_open(&ki2_projected_constants, constants, (size_t)count));
    free(constants);
    ki2_mode = 0;
    ki2_stage_state_init(&ki2_state, 0);
    ki2_ready = 0;
    ki2_composed = 0;
    memset(ki2_frame, 0, sizeof ki2_frame);
    fprintf(stderr, "STAGE index=%u name=%s ki2_source=%u physics=3 runtime=projected objects=%u\n",
            selected, ki_stage_name(), ki2_projected_asset.source_id,
            ki2_projected_asset.object_count);
}

static void ki2_prop_banks_load(void) {
    int count;
    ki2_particle_bank = ki_asset_load("/ki2/scenery-particles.bin", &count);
    assert(ki2_scenery_particle_asset_open(&ki2_particle_asset, ki2_particle_bank, (size_t)count));
    ki2_prop_bank = ki_asset_load("/ki2/scenery-props.bin", &count);
    assert(ki2_scenery_prop_asset_open(&ki2_prop_asset, ki2_prop_bank, (size_t)count));
    if (selected == DESKTOP_STAGE_KI2_CASTLE || selected == DESKTOP_STAGE_KI2_JUNGLE ||
        selected == DESKTOP_STAGE_KI2_MUSEUM || selected == DESKTOP_STAGE_KI2_STONEHENGE ||
        selected == DESKTOP_STAGE_KI2_STREET) {
        ki2_debris_bank = ki_asset_load("/ki2/scenery-debris.bin", &count);
        assert(ki2_scenery_debris_asset_open(&ki2_debris_asset, ki2_debris_bank, (size_t)count));
    }
    if (ki2_live_weather_index(selected)) {
        ki2_weather_bank = ki_asset_load("/ki2/scenery-weather.bin", &count);
        assert(ki2_scenery_weather_asset_open(&ki2_weather_asset, ki2_weather_bank, (size_t)count));
        ki2_prop_asset.weather_art = ki2_weather_asset.art;
    }
}

static void ki2_flat_select(void) {
    Ki2StageMetadata metadata;
    assert(ki2_stage_asset_open(&ki2_asset, bank, bytes, &metadata.source_slot,
                                &metadata.source_mode, &metadata.camera_divisor));
    ki2_mode = metadata.source_mode;
    if (ki2_has_props()) {
        ki2_prop_banks_load();
    }
    ki2_stage_state_init(&ki2_state, ki2_mode);
    ki2_ready = 0;
    memset(ki2_frame, 0, sizeof ki2_frame);
    if (ki2_has_bridge()) {
        int count;
        uint8_t *seed = ki_asset_load("/ki2/stage05/bridge.bin", &count);
        assert(ki2_layered_asset_open(&ki2_bridge_asset, &ki2_asset, seed, (size_t)count));
        free(seed);
        memset(&ki2_bridge, 0, sizeof ki2_bridge);
    }
    fprintf(stderr, "STAGE index=%u name=%s ki2_source=%u physics=3 source_divisor=%u\n", selected,
            ki_stage_name(), metadata.source_slot, metadata.camera_divisor);
}

static void castle_rooftop_select(void) {
    assert(ki_projected_asset_open(&projected_asset, bank, bytes, 6));
    assert(ki_projected_draw_asset_open(&projected_draw, &projected_asset) &&
           ki_projected_draw_mixed_actor6(&projected_draw));
    assert(ki_projected_scene6_boot(&projected_initial6, &projected_asset));
    assert(ki_projected_materials_open(&projected_materials, &projected_asset));
    assert(ki_projected_screen6_open(&projected_screen6, &projected_asset));
    assert(ki_projected_world6_open(&projected_world6, &projected_asset));
    open_projected_sprites();
    memset(projected_palette8, 0, sizeof projected_palette8);
    ki_projected_palettes8(projected_palette8);
    load_projected_palette7();
    fprintf(stderr,
            "STAGE index=%u name=%s original=6 runtime=6 points=%u world_mode=1 sprites=4 "
            "music=%u,%u,%u,%u\n",
            selected, ki_stage_name(), projected_asset.point_count, stages[selected].music[0],
            stages[selected].music[1], stages[selected].music[2], stages[selected].music[3]);
}

static void chicago_rooftop_select(void) {
    assert(ki_projected_asset_open(&projected_asset, bank, bytes, 7));
    assert(ki_projected_draw_asset_open(&projected_draw, &projected_asset));
    assert(ki_projected_draw_actor_tail7(&projected_draw));
    assert(ki_projected_scene7_boot(&projected_initial7, &projected_asset));
    assert(ki_projected_materials_open(&projected_materials, &projected_asset));
    assert(ki_projected_screen7_open(&projected_screen7, &projected_asset));
    open_projected_sprites();
    memset(projected_palette7, 0, sizeof projected_palette7);
    ki_projected_palettes8(projected_palette7);
    load_projected_palette7();
    for (unsigned i = 10; i < 20; ++i) {
        memcpy(projected_palette7[i], projected_palette7[i - 10], sizeof projected_palette7[i]);
    }
    fprintf(stderr,
            "STAGE index=%u name=%s original=7 runtime=6 points=%u world_mode=0 sprites=4 "
            "music=44,45,45,47\n",
            selected, ki_stage_name(), projected_asset.point_count);
}

static void desert_rooftop_select(void) {
    load_projected_palette7();
    assert(ki_projected_asset_open(&projected_asset, bank, bytes, 8));
    assert(ki_projected_draw_asset_open(&projected_draw, &projected_asset));
    assert(ki_projected_draw_actor_tail8(&projected_draw));
    assert(ki_projected_scene8_boot(&projected_initial8, &projected_asset));
    assert(ki_projected_materials_open(&projected_materials, &projected_asset));
    assert(ki_projected_screen8_open(&projected_screen8, &projected_asset));
    assert(ki_projected_world8_open(&projected_world8, &projected_asset));
    memset(projected_palette8, 0, sizeof projected_palette8);
    ki_projected_palettes8(projected_palette8);
    fprintf(stderr,
            "STAGE index=%u name=%s original=8 runtime=6 points=%u owned_sort=8 "
            "music=20,21,21,23\n",
            selected, ki_stage_name(), projected_asset.point_count);
}

static void sky_platform_select(void) {
    load_projected_palette7();
    assert(ki_projected_asset_open(&projected_asset, bank, bytes, 9));
    assert(ki_projected_draw_asset_open(&projected_draw, &projected_asset));
    assert(ki_projected_draw_static_actor_tail9(&projected_draw));
    ki_projected_scene_init(&projected_initial, &projected_asset);
    memset(projected_palette, 0, sizeof projected_palette);
    ki_projected_palette9(projected_palette[9]);
    fprintf(stderr,
            "STAGE index=%u name=%s original=9 runtime=6 points=%u stable_order=1 "
            "music=44,45,45,47\n",
            selected, ki_stage_name(), projected_asset.point_count);
}

static void layered_select(void) {
    assert(ki_layered_asset_open(&layered_asset, &layered_initial, bank, bytes));
    assert(layered_initial.original_stage == (ki_stage_is_canyon() ? 5u : 20u) &&
           layered_initial.mode == (unsigned)ki_stage_is_coliseum());
    fprintf(stderr, "STAGE index=%u name=%s original=%u runtime=5 mode=%u music=%u,%u,%u,%u\n",
            selected, ki_stage_name(), layered_initial.original_stage, layered_initial.mode,
            stages[selected].music[0], stages[selected].music[1], stages[selected].music[2],
            stages[selected].music[3]);
}

static void flat_select(void) {
    assert(be32(bank) == 0x4b494743 && be32(bank + 4) == 2 && be32(bank + 8) == bytes);
    assert(be32(bank + 12) == W && be32(bank + 16) == H && be32(bank + 20) == 8);
    frame_count = be32(bank + 24);
    motion_count = be32(bank + 44);
    assert(frame_count == stages[selected].frames && motion_count == stages[selected].maps);
    assert(be32(bank + 48) == 1200 && be32(bank + 52) == 2700 && be32(bank + 56) == N);
    key_offset = be32(bank + 28);
    descriptor_offset = be32(bank + 36);
    motion_offset = be32(bank + 40);
    assert(key_offset + 8 * N * 2 <= bytes && descriptor_offset + frame_count * 16 <= bytes &&
           motion_offset + motion_count * 1200 <= bytes);
    if (stages[selected].guard_last_view) {
        fprintf(stderr, "STAGE_BOUNDARY provisional_guard=799 original_inclusive=800 "
                        "invalid_descriptor=100\n");
    }
    fprintf(stderr, "STAGE index=%u name=%s divisor=%u music=%u,%u,%u,%u\n", selected,
            ki_stage_name(), stages[selected].divisor, stages[selected].music[0],
            stages[selected].music[1], stages[selected].music[2], stages[selected].music[3]);
}

void ki_stage_select(unsigned stage) {
    assert(stage < sizeof(stages) / sizeof(*stages));
    if (bank && selected == stage) {
        return;
    }
    memset(ki2_frame_guard, 0, sizeof ki2_frame_guard);
    memset(&ki2_launch, 0, sizeof ki2_launch);
    memset(&ki2_screen_weather, 0, sizeof ki2_screen_weather);
    ki2_weather_clock = 0;
    ki2_ground_counter = 0;
    memset(ki2_ground_birth, 0, sizeof ki2_ground_birth);
    free(bank);
    free(wide_views);
    free(ki2_debris_bank);
    ki2_debris_bank = NULL;
    free(ki2_weather_bank);
    ki2_weather_bank = NULL;
    free(ki2_particle_bank);
    free(ki2_prop_bank);
    ki2_particle_bank = ki2_prop_bank = NULL;
    wide_views = NULL;
    selected = stage;
    last_frame = last_scroll = -1;
    int n;
    bank = ki_asset_load(stages[selected].path, &n);
    bytes = n;
    assert(n >= 64);
    if (ki_stage_is_ki2()) {
        if (ki_stage_is_ki2_projected()) {
            ki2_projected_select();
        } else {
            ki2_flat_select();
        }
        return;
    }
    if (ki_stage_is_projected()) {
        free(fall_bank);
        char path[64];
        snprintf(path, sizeof path, "/stage%u/fall.bin", ki_stage_original());
        int size;
        fall_bank = ki_asset_load(path, &size);
        assert(size > 0 && ki_fall_open(&fall_asset, fall_bank, (size_t)size, ki_stage_original()));
    }
    if (is_castle_rooftop()) {
        castle_rooftop_select();
    } else if (is_chicago_rooftop()) {
        chicago_rooftop_select();
    } else if (is_desert_rooftop()) {
        desert_rooftop_select();
    } else if (ki_stage_is_projected()) {
        sky_platform_select();
    } else if (ki_stage_is_layered()) {
        layered_select();
    } else {
        flat_select();
    }
}

void ki_stage_init(void) {
    ki_stage_select(0);
}

static void decode(unsigned frame) {
    assert(frame < frame_count);
    const uint8_t *d = bank + descriptor_offset + frame * 16;
    unsigned key = be32(d), offset = be32(d + 4);
    assert(key < 8);
    assert(!offset || (be32(d + 8) == 2700 && offset + 2700 * 4 <= bytes));
    for (unsigned i = 0; i < 4800; ++i) {
        unsigned ref = (i / 80) * 4 * W + (i % 80) * 4;
        if (offset) {
            unsigned bit = i * 18, word = bit / 32, shift = bit % 32;
            ref = (be32(bank + offset + word * 4) << shift) >> 14;
            if (shift >= 15) {
                ref |= be32(bank + offset + (word + 1) * 4) >> (46 - shift);
            }
        }
        unsigned source = key * N + ref;
        assert(source + 3 * W + 3 < 8 * N);
        for (unsigned y = 0; y < 4; ++y) {
            for (unsigned x = 0; x < 4; ++x) {
                raw[(i / 80 * 4 + y) * W + i % 80 * 4 + x] =
                    be16(bank + key_offset + (source + y * W + x) * 2);
            }
        }
    }
    for (unsigned i = 0; i < N; ++i) {
        half[i] = average(raw[i], raw[i + 1 < N ? i + 1 : i]);
    }
    last_frame = frame;
}

static void prepare(unsigned scroll) {
    scroll = normalized(scroll);
    if ((int)scroll == last_scroll) {
        return;
    }
    unsigned frame = scroll / 8, fraction = scroll & 7;
    if ((int)frame != last_frame) {
        decode(frame);
    }
    if (!fraction) {
        memcpy(warped, raw, sizeof(raw));
    } else {
        assert(frame < motion_count);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                int motion = (int8_t)bank[motion_offset + frame * 1200 + y / 8 * 40 + x / 8];
                int shift = (motion * (int)fraction) >> 3, source = y * W + x + (shift >> 1);
                /* Half-plane guard semantics match N64 whole-image clamping. */
                uint16_t value;
                if (source < 0) {
                    value = (shift & 1) ? average(raw[0], raw[0]) : raw[0];
                } else if (source >= N) {
                    value = (shift & 1) ? average(raw[N - 1], raw[N - 1]) : raw[N - 1];
                } else {
                    value = (shift & 1) ? half[source] : raw[source];
                }
                warped[y * W + x] = value;
            }
        }
    }
    last_scroll = scroll;
}

int ki_stage_supports_wide(void) {
    return !ki_stage_is_ki2() && !ki_stage_is_layered() && !ki_stage_is_projected();
}

static void wide_prepare_views(void) {
    if (wide_views) {
        return;
    }
    wide_views = malloc((size_t)frame_count * N * sizeof(*wide_views));
    assert(wide_views);
    int saved = last_frame;
    for (unsigned f = 0; f < frame_count; ++f) {
        decode(f);
        memcpy(wide_views + (size_t)f * N, raw, sizeof raw);
    }
    if (saved >= 0) {
        decode((unsigned)saved);
    } else {
        last_frame = -1;
    }
}

static int wide_reflect(int x) {
    while (x < 0 || x >= W) {
        x = x < 0 ? -x - 1 : 2 * W - 1 - x;
    }
    return x;
}

/* Side samples follow the original horizontal motion, without row-wise
 * patch searches, brightness correction or frame-dependent blending bands. */
static uint16_t wide_source(int x, int y, unsigned scroll) {
    unsigned f = scroll / 8, fraction = scroll & 7;
    int q = x * 256;
    if (f < motion_count) {
        int col = x < 0 ? 0 : x >= W ? 39 : x / 8;
        q += (int8_t)bank[motion_offset + f * 1200 + y / 8 * 40 + col] * (int)fraction * 16;
    }
    /* Skull Chamber's camera views form a ring. Other banks end at their last view.
     * Mountain Shrine also has negative parallax: walk toward the camera that actually
     * owns the missing pixels instead of assuming all layers move right. */
    for (unsigned step = 0; step < frame_count && (q < 0 || q >= W * 256); ++step) {
        unsigned previous = f ? f - 1 : frame_count - 1, next = (f + 1) % frame_count;
        int can_previous = f > 0 || stages[selected].wrap;
        int can_next = f + 1 < frame_count || stages[selected].wrap;
        unsigned col = q < 0 ? 0 : 39;
        int before = can_previous && previous < motion_count
                         ? (int8_t)bank[motion_offset + previous * 1200 + y / 8 * 40 + col]
                         : 0;
        int after = can_next && f < motion_count
                        ? (int8_t)bank[motion_offset + f * 1200 + y / 8 * 40 + col]
                        : 0;
        if (can_previous && ((q < 0 && before >= 0) || (q >= W * 256 && before < 0))) {
            q += before * 128;
            f = previous;
        } else if (can_next && ((q < 0 && after < 0) || (q >= W * 256 && after >= 0))) {
            q -= after * 128;
            f = next;
        } else {
            break; /* Stationary layer or unavailable edge art: reflect it. */
        }
    }
    int ix = q >= 0 ? q / 256 : -((-q + 255) / 256), fraction_x = q - ix * 256;
    unsigned a = wide_views[(size_t)f * N + y * W + wide_reflect(ix)];
    unsigned b = wide_views[(size_t)f * N + y * W + wide_reflect(ix + 1)];
    unsigned r = ((a >> 11) * (256 - fraction_x) + (b >> 11) * fraction_x + 128) >> 8;
    unsigned g = (((a >> 6) & 31) * (256 - fraction_x) + ((b >> 6) & 31) * fraction_x + 128) >> 8;
    unsigned blue =
        (((a >> 1) & 31) * (256 - fraction_x) + ((b >> 1) & 31) * fraction_x + 128) >> 8;
    return (r << 11) | (g << 6) | (blue << 1) | 1;
}

/* Original fractional warping intentionally uses whole-frame linear addresses.
 * At either edge that can fetch a neighboring row; ordinary arcade
 * presentation clears313..319. Widescreen exposes both edges, so repair
 * only invalid row-local samples before drawing actors, shadows and HUD. */
int ki_stage_wide_center(uint16_t *pixels, unsigned scroll, int offset) {
    if (!pixels || !ki_stage_supports_wide()) {
        return 0;
    }
    wide_prepare_views();
    scroll = normalized(scroll);
    unsigned f = scroll / 8, fraction = scroll & 7;
    if (!fraction) {
        return 1;
    }
    for (int y = 0; y < H; ++y) {
        if (y + offset >= 0 && y + offset < H) {
            for (int x = 0; x < W; ++x) {
                int m = (int8_t)bank[motion_offset + f * 1200 + y / 8 * 40 + x / 8];
                int shift = (m * (int)fraction) >> 3, source = x + (shift >> 1);
                if (source < 0 || source + (shift & 1) >= W) {
                    pixels[(y + offset) * W + x] = wide_source(x, y, scroll);
                }
            }
        }
    }
    return 1;
}

int ki_stage_wide_background(uint16_t *pixels, unsigned scroll, int offset) {
    if (!pixels || !ki_stage_supports_wide()) {
        return 0;
    }
    wide_prepare_views();
    scroll = normalized(scroll);
    for (int y = 0; y < H; ++y) {
        int sy = y - offset;
        if (sy < 0) {
            sy = 0;
        }
        if (sy >= H) {
            sy = H - 1;
        }
        for (int out = 0; out < KI_WIDE_WIDTH; ++out) {
            int x = out - KI_WIDE_MARGIN;
            if (x < 0 || x >= W) {
                pixels[y * KI_WIDE_WIDTH + out] = wide_source(x, sy, scroll);
            }
        }
    }
    return 1;
}

void ki_stage_render(uint16_t *pixels, unsigned scroll, int offset) {
    assert(!ki_stage_is_layered() && !ki_stage_is_projected());
    prepare(scroll);
    /* The exposed shake rows retain this framebuffer's previous contents. */
    for (int y = 0; y < H; ++y) {
        if (y + offset >= 0 && y + offset < H) {
            memcpy(pixels + (y + offset) * W, warped + y * W, W * 2);
        }
    }
}

/* The ordinary entrance camera can also cross below the deck.
 * Fall composition owns its repeated projection and victim pass. */
static void rooftop_order(const KiGame *g, unsigned order[4]) {
    if (g->simulation.stage_fall_ticks) {
        for (unsigned i = 0; i < 4; i++) {
            order[i] = i;
        }
    } else {
        assert(ki_projected_root_order(&projected_asset, g->simulation.projected_motion.origin[1],
                                       order));
    }
}

static int compose_chicago_rooftop(uint16_t *p, const KiGame *g, KiStageActorsDraw actors,
                                   void *context) {
    const KiProjectedScene7 *z = &g->projected_scene7;
    assert(g->simulation.stage == KI1_STAGE_CHICAGO_ROOFTOP && z->initialized);
    KiProjectedScene scene = {.point_count = KI_CHICAGO_ROOFTOP_POINTS};
    KiProjectedDrawState state;
    KiProjectedDrawStats stats = {0};
    memcpy(scene.world, z->world, sizeof z->world);
    memcpy(scene.projected, z->projected, sizeof z->projected);
    KiProjectedMotion motion = g->simulation.projected_motion;
    if (g->simulation.stage_fall_ticks) {
        /* The tick retains the final repeated projection. Reconstruct the
         * ordinary visible projection without changing canonical state. */
        ki_layered_project_count(&motion.camera, scene.world, scene.projected,
                                 KI_CHICAGO_ROOFTOP_POINTS);
        ki_projected_motion_origin(&motion);
    }
    ki_projected_draw_state_init(&state, &projected_draw);
    ki_projected_draw_begin(&state, &projected_draw);
    for (unsigned i = 0; i < N; ++i) {
        layered_pixels[i] = ki_fx_bgr(p[i]);
    }
    assert(ki_projected_screen7_feedback_background(
        layered_pixels, &projected_screen7, &z->screen, z->monitor_draw_frame,
        z->monitor_draw_installed, z->draw_feedback, z->draw_feedback_installed));
    for (unsigned i = 0; i < 8; ++i) {
        assert(ki_projected_screen7_overlay(layered_pixels, &projected_screen7, &z->screen, i));
    }
    assert(ki_projected_palette20(projected_palette7[20],
                                  g->simulation.projected_motion.wobble_phase));
    KiProjectedDrawView view = {.palette = (const uint16_t (*)[16])projected_palette7,
                                .palette_count = 21,
                                .palette_stride = 64,
                                .palette_sizes = palette7_sizes,
                                .palette7 = &projected_palette7_memory,
                                .palette7_phase = g->simulation.projected_motion.wobble_phase};
    memcpy(view.origin, motion.origin, sizeof view.origin);
    /* During a fall the original common actor pass precedes the tower.
     * Its opaque walls can cover the survivor, then only the victim returns. */
    if (g->simulation.stage_fall_ticks && actors &&
        !actors(layered_pixels, g, KI_STAGE_ACTORS_BGR, context)) {
        return 0;
    }
    unsigned order[4];
    rooftop_order(g, order);
    for (unsigned i = 0; i < 4; ++i) {
        if (order[i] == 3) {
            if (!g->simulation.stage_fall_ticks && actors &&
                !actors(layered_pixels, g, KI_STAGE_ACTORS_BGR, context)) {
                return 0;
            }
            continue;
        }
        assert(ki_projected_draw_root7(layered_pixels, &projected_draw, &state, &scene, &view,
                                       &projected_materials, projected_sprites7, order[i], &stats));
    }
    if (g->simulation.stage_fall_ticks) {
        assert(ki_projected_draw_fall7(layered_pixels, &projected_draw, &state, &scene, &motion,
                                       &view, &projected_materials, projected_sprites7, &stats));
    }
    if (g->simulation.stage_fall_ticks && actors &&
        !actors(layered_pixels, g, KI_STAGE_ACTORS_BGR | KI_PROJECTED_ACTORS_FALL_VICTIM,
                context)) {
        return 0;
    }
    for (unsigned i = 0; i < N; ++i) {
        p[i] = ki_fx_rgba(layered_pixels[i]);
    }
    return 1;
}

/* Desert Rooftop background and overlays, sorted geometry, and flying objects. */
static int desert_rooftop_back(uint16_t *p, const KiGame *g, KiStageActorsDraw actors,
                               void *context) {
    const KiProjectedScene8 *z = &g->projected_scene8;
    assert(g->simulation.stage == KI1_STAGE_DESERT_ROOFTOP && z->initialized);
    KiProjectedScene scene = {.point_count = KI_DESERT_ROOFTOP_STATIC_POINTS};
    KiProjectedDrawState state;
    KiProjectedDrawStats stats = {0};
    memcpy(scene.world, z->world, sizeof z->world);
    memcpy(scene.projected, z->projected, sizeof z->projected);
    ki_projected_draw_state_init(&state, &projected_draw);
    ki_projected_draw_begin(&state, &projected_draw);
    const KiProjectedDrawNode *root = &projected_draw.node[projected_draw.root[0]];
    for (unsigned i = 0; i < 8; ++i) {
        state.order[root->first + i] = projected_draw.link[root->first + z->order[i]];
    }
    /* Original partial background writes retain incoming framebuffer rows.
     * Composition is pure given this explicit buffer and canonical state. */
    for (unsigned i = 0; i < N; ++i) {
        layered_pixels[i] = ki_fx_bgr(p[i]);
    }
    assert(ki_projected_screen8_background(layered_pixels, &projected_screen8, &z->screen));
    for (unsigned i = 0; i < 3; ++i) {
        assert(ki_projected_screen8_overlay(layered_pixels, &projected_screen8, &z->screen, i));
    }
    if (g->simulation.stage_fall_ticks && actors &&
        !actors(layered_pixels, g, KI_STAGE_ACTORS_BGR, context)) {
        return 0;
    }
    KiProjectedDrawView view = {.palette = (const uint16_t (*)[16])projected_palette8,
                                .palette_count = 20,
                                .palette_stride = 64,
                                .palette_sizes = palette8_sizes,
                                .palette7 = &projected_palette7_memory};
    memcpy(view.origin, g->simulation.projected_motion.origin, sizeof view.origin);
    unsigned order[4];
    rooftop_order(g, order);
    for (unsigned pass = 0; pass < 4; ++pass) {
        if (order[pass] != 3) {
            assert(ki_projected_draw_root_materials(layered_pixels, &projected_draw, &state, &scene,
                                                    &view, &projected_materials, order[pass],
                                                    &stats));
            continue;
        }
        scene.point_count = KI_DESERT_ROOFTOP_POINTS;
        for (unsigned i = 0; i < 4; ++i) {
            for (unsigned shadow = 0; shadow < 2; ++shadow) {
                assert(ki_projected_world8_draw(layered_pixels, &projected_world8, &z->objects,
                                                &scene, i, shadow));
            }
        }
        scene.point_count = KI_DESERT_ROOFTOP_STATIC_POINTS;
        if (!g->simulation.stage_fall_ticks && actors &&
            !actors(layered_pixels, g, KI_STAGE_ACTORS_BGR, context)) {
            return 0;
        }
    }
    for (unsigned i = 0; i < N; ++i) {
        p[i] = ki_fx_rgba(layered_pixels[i]);
    }
    return 1;
}

/* The decoded sky and the three Sky Platform geometry roots. */
static int sky_platform_back(uint16_t *p, const KiGame *g, KiStageActorsDraw behind_deck,
                             void *context) {
    assert(g->simulation.stage == KI1_STAGE_SKY_PLATFORM && g->projected_scene.initialized);
    KiProjectedScene scene = {.point_count = KI_SKY_PLATFORM_POINTS};
    KiProjectedDrawState state;
    KiProjectedDrawStats stats = {0};
    memcpy(scene.world, g->projected_scene.world, sizeof g->projected_scene.world);
    memcpy(scene.projected, g->projected_scene.projected, sizeof g->projected_scene.projected);
    ki_projected_draw_state_init(&state, &projected_draw);
    ki_projected_draw_begin(&state, &projected_draw);
    assert(ki_projected_sky_platform_decode(layered_pixels, &projected_asset,
                                            g->simulation.projected_motion.sky_phase));
    if (behind_deck && !behind_deck(layered_pixels, g, KI_STAGE_ACTORS_BGR, context)) {
        return 0;
    }
    KiProjectedDrawView view = {
        .palette = projected_palette, .palette_count = 20, .palette7 = &projected_palette7_memory};
    memcpy(view.origin, g->simulation.projected_motion.origin, sizeof view.origin);
    for (unsigned root = 0; root < 3; ++root) {
        assert(ki_projected_draw_root(layered_pixels, &projected_draw, &state, &scene, &view, root,
                                      &stats));
    }
    /* Validated actor-tail contract: root3 calls the existing common
     * fighters/effects pass next; source19150 is inactive for this asset. */
    for (unsigned i = 0; i < N; ++i) {
        p[i] = ki_fx_rgba(layered_pixels[i]);
    }
    return 1;
}

void ki_stage_back(uint16_t *p, const KiGame *g) {
    if (ki_stage_is_ki2()) {
        ki_stage_tick(g);
        for (unsigned i = 0; i < N; ++i) {
            p[i] = ki_fx_rgba((unsigned)ki2_frame[i * 2] | (unsigned)ki2_frame[i * 2 + 1] << 8);
        }
        return;
    }
    assert(!is_castle_rooftop()); /* Mixed actors must stay inside the sorted graph. */
    if (is_chicago_rooftop()) {
        (void)compose_chicago_rooftop(p, g, NULL, NULL);
        return;
    }
    if (is_desert_rooftop()) {
        (void)desert_rooftop_back(p, g, NULL, NULL);
        return;
    }
    if (ki_stage_is_projected()) {
        (void)sky_platform_back(p, g, NULL, NULL);
        return;
    }
    if (!ki_stage_is_layered()) {
        ki_stage_render(p, ki_stage_scroll(g->simulation.camera_x_q8),
                        (g->simulation.camera_y_q8 - 218112) / 256);
        return;
    }
    const KiLayeredScene *z = &g->layered_scene;
    assert(g->simulation.stage == (ki_stage_is_canyon() ? 5u : 20u) && z->initialized);
    /* Pure, fully regenerated composition. Uncovered rows are black rather
     * than stale double-buffer contents; original full-scene acceptance open. */
    memset(layered_pixels, 0, sizeof(layered_pixels));
    ki_layered_sky(layered_pixels, &layered_asset, &z->view);
    ki_layered_edge(layered_pixels, &layered_asset, &z->view);
    ki_layered_blend(layered_pixels, &layered_asset, &z->view);
    ki_layered_panorama(layered_pixels, &layered_asset, &z->view);
    ki_layered_clouds(layered_pixels, &layered_asset, z->draw_clouds, 6);
    ki_layered_objects(layered_pixels, &layered_asset, z->draw_objects, 4, z->view.shake >> 1);
    if (ki_stage_is_canyon()) {
        assert(g->canyon_scene.initialized);
        ki_layered_canyon_geometry(layered_pixels, &layered_asset, &g->canyon_scene.geometry);
    }
    ki_layered_foreground(layered_pixels, &layered_asset, g->simulation.stage_points + 1, 0);
    for (unsigned i = 0; i < N; ++i) {
        p[i] = ki_fx_rgba(layered_pixels[i]);
    }
}

void ki_stage_front(uint16_t *p, const KiGame *g) {
    if (ki_stage_is_ki2() && ki2_has_props()) {
        for (unsigned i = 0; i < N; ++i) {
            layered_pixels[i] = ki_fx_bgr(p[i]);
        }
        assert(ki2_prop_draw(layered_pixels, 1));
        if (ki2_has_particles()) {
            assert(ki2_fire_draw(layered_pixels, g, 1));
        }
        if (ki2_screen_weather_index(selected)) {
            assert(ki2_screen_weather_draw(&ki2_screen_weather, layered_pixels, N,
                                           ki2_prop_slot(selected), ki2_weather_clock, 0));
        }
        if (selected == DESKTOP_STAGE_KI2_CASTLE && ki2_castle.draw_level) {
            assert(ki2_screen_flash(layered_pixels, ki2_castle.draw_level, ki2_castle.draw_mode));
        }
        if (selected == DESKTOP_STAGE_KI2_MUSEUM && ki2_museum.draw_level) {
            assert(ki2_screen_flash(layered_pixels, ki2_museum.draw_level, ki2_museum.draw_mode));
        }
        if (selected == DESKTOP_STAGE_KI2_SPACESHIP && ki2_spaceship.draw_level) {
            assert(ki2_screen_flash(layered_pixels, ki2_spaceship.draw_level, 0));
        }
        for (unsigned i = 0; i < N; ++i) {
            p[i] = ki_fx_rgba(layered_pixels[i]);
        }
        return;
    }
    if (ki_stage_is_ki2() && ki2_has_bridge()) {
        for (unsigned i = 0; i < N; ++i) {
            layered_pixels[i] = ki_fx_bgr(p[i]);
        }
        assert(ki2_layered_stage_front(layered_pixels, &ki2_bridge_asset, &ki2_bridge));
        for (unsigned i = 0; i < N; ++i) {
            p[i] = ki_fx_rgba(layered_pixels[i]);
        }
        return;
    }
    if (!ki_stage_is_layered()) {
        return;
    }
    for (unsigned i = 0; i < N; ++i) {
        layered_pixels[i] = ki_fx_bgr(p[i]);
    }
    ki_layered_foreground(layered_pixels, &layered_asset, g->simulation.stage_points + 1, 1);
    for (unsigned i = 0; i < N; ++i) {
        p[i] = ki_fx_rgba(layered_pixels[i]);
    }
}

typedef struct {
    const KiGame *game;
    KiStageActorsDraw actors;
    void *context;
    const KiProjectedScene *scene;
    bool actors_behind_roof;
} Mixed6;

static int mixed6_actors(uint16_t *p, void *context) {
    const Mixed6 *c = context;
    KiProjectedScene scene = *c->scene;
    scene.point_count = KI_CASTLE_ROOFTOP_POINTS;
    for (unsigned i = 0; i < 8; ++i) {
        for (unsigned shadow = 0; shadow < 2; ++shadow) {
            if (!ki_projected_world6_draw(p, &projected_world6, &c->game->projected_scene6.objects,
                                          &scene, i, shadow)) {
                return 0;
            }
        }
    }
    return c->actors_behind_roof || c->actors(p, c->game, KI_STAGE_ACTORS_BGR, c->context);
}

typedef struct {
    const KiGame *game;
    KiStageActorsDraw actors;
    void *context;
} Ki2ActorDraw;

static int ki2_projected_actors(uint16_t *p, void *context) {
    Ki2ActorDraw *c = context;
    KiGame view = *c->game;
    for (unsigned i = 0; i < 2; ++i) {
        KiFighter *f = &view.simulation.fighters[i];
        int32_t point[3] = {0};
        ki_stage_project_point(NULL, f->x_q8, f->elevation_q8, 68608 + f->depth_q8, point);
        if (point[2] <= 0) {
            point[0] = point[1] = -1000 * 65536;
            f->shadow_hidden = true;
            point[2] = 512;
        }
        point[0] += f->jitter_offset * 65536;
        f->screen_x_q16 = point[0];
        f->screen_y_q16 = point[1];
        f->screen_x = point[0] / 65536.0f;
        f->screen_y = point[1] / 65536.0f;
        f->projection_scale = (unsigned)point[2] >> 9;
    }
    int64_t original_dx =
        (int64_t)c->game->simulation.fighters[1].x_q8 - c->game->simulation.fighters[0].x_q8;
    int64_t screen_dx = (int64_t)view.simulation.fighters[1].screen_x_q16 -
                        view.simulation.fighters[0].screen_x_q16;
    int mirror = original_dx && screen_dx && ((original_dx < 0) != (screen_dx < 0));
    if (mirror) {
        for (unsigned i = 0; i < 2; ++i) {
            view.simulation.fighters[i].facing = -view.simulation.fighters[i].facing;
        }
    }
    for (unsigned i = 2; i < 32; ++i) {
        KiEffect *effect = &view.effects.actors[i];
        if (!effect->type) {
            continue;
        }
        int32_t point[3] = {effect->sx, effect->sy, 0};
        ki_stage_project_point(NULL, effect->x, effect->y, effect->z, point);
        effect->sx = point[0];
        effect->sy = point[1];
        effect->scale = point[2] > 0 ? point[2] >> 9 : 0;
        if (mirror) {
            effect->facing = -effect->facing;
        }
    }
    return c->actors(p, &view, 1, c->context);
}

/* KI1 Ultra launch heights exceed the imported flat-stage mask's fixed-slope
 * floor-offset domain. Project the actual ground point; the actor itself
 * retains its real airborne pose and trajectory. Returns -1 to draw, or the
 * result when nothing is drawn. */
static int ultra_ground_anchor(const KiStageFighterGroundContext *c, const KiFighter *f,
                               const uint8_t *mask, unsigned sy, int32_t *anchor_x,
                               int32_t *anchor_y) {
    int32_t floor[3];
    ki_simulation_project_point(&c->game->simulation, f->x_q8,
                                f->elevation_q8 - f->shadow_height_q8, 68608 + f->depth_q8, floor);
    if (floor[2] > 0) {
        *anchor_x = floor[0];
        if (selected == DESKTOP_STAGE_KI2_SHIP) {
            floor[1] -= ki2_scenery_ship_bob_value(ki2_ship_phase) * 65536;
        }
        if (selected == DESKTOP_STAGE_KI2_STREET) {
            int64_t reflected = (int64_t)floor[1] * 2 - f->screen_y_q16;
            /* A high body's reflection is wholly below this viewport. */
            int64_t first = (((reflected >> 8) * 16 + 2048 -
                              ((int64_t)(int16_t)ki_fx_le16(mask + 2) - 4) * sy) >>
                             12);
            int64_t rows = (int64_t)ki_fx_le16(mask + 6) * sy >> 12;
            if (first >= 240 || first + rows <= 0) {
                return 1;
            }
            if (reflected < INT32_MIN || reflected > INT32_MAX) {
                return 0;
            }
            *anchor_y = (int32_t)reflected;
        } else {
            *anchor_y = floor[1];
        }
    }
    return -1;
}

/* The floor and airborne body have different perspective scales. The fixed
 * source screen-slope adapter is valid only in its original low view, so
 * anchor the mask on the actual projected spring/mesh floor. Returns -1 to
 * draw, or 1 when the mask is not visible. */
static int projected_ground_anchor(const KiStageFighterGroundContext *c, const KiFighter *f,
                                   const uint8_t *mask, int32_t *anchor_x, int32_t *anchor_y,
                                   unsigned *sx, unsigned *sy) {
    int32_t floor[3];
    if (ki2_has_bridge()) {
        ki_stage_bridge_project_point((void *)c->game, f->x_q8,
                                      f->elevation_q8 - f->shadow_height_q8, 68608 + f->depth_q8,
                                      floor);
    } else {
        ki_stage_project_point(NULL, f->x_q8, f->elevation_q8 - f->shadow_height_q8,
                               68608 + f->depth_q8, floor);
    }
    if (floor[2] <= 0) {
        return 1;
    }
    *anchor_x = floor[0];
    *anchor_y = floor[1];
    unsigned scale = (unsigned)floor[2] >> 9;
    *sx = f->sprite_scale_x ? (scale * f->sprite_scale_x) >> 12 : scale;
    *sy = scale >> 1;
    if (f->sprite_scale_y) {
        *sy = (*sy * f->sprite_scale_y) >> 12;
    }
    if (!*sx || *sy < 2) {
        return 1;
    }
    int64_t origin_y = ((int64_t)((int16_t)ki_fx_le16(mask + 2) - 4) * *sy) >> 12;
    int64_t first = (((int64_t)(*anchor_y >> 8) * 16 + 2048 - origin_y * *sy) >> 12);
    int64_t rows = (int64_t)ki_fx_le16(mask + 6) * *sy >> 12;
    if (first >= 240 || first + rows <= 0) {
        return 1;
    }
    return -1;
}

/* The fighter's world X in the basis of the stage's light. */
static int32_t ground_light_x(const KiStageFighterGroundContext *c, const KiFighter *f) {
    if (ki_stage_is_ki2_projected()) {
        return f->x_q8 - 264 * 256;
    } else if (ki2_has_props()) {
        return ki2_flat_world_x(f->x_q8);
    } else {
        /* Preserve the native flat body anchor while expressing the light
         * in the imported camera's world-X basis. No fighter motion changes. */
        int32_t camera = ki2_has_bridge() ? ki2_bridge.camera.value[0] : ki2_fire.camera.value[0];
        float offset = (float)(camera - c->game->simulation.camera_x_q8) / (65536.0f * 0.0000152f);
        return f->x_q8 + (int32_t)lrintf(offset);
    }
}

int ki_stage_fighter_ground(void *context, uint16_t *p, const KiFighter *f, const uint8_t *mask,
                            size_t mask_bytes, const uint16_t *colors) {
    const KiStageFighterGroundContext *c = context;
    assert(c && c->game && ki_stage_is_ki2());
    unsigned scale = f->projection_scale ? f->projection_scale : 4096;
    unsigned sx = f->sprite_scale_x ? (scale * f->sprite_scale_x) >> 12 : scale;
    unsigned sy = selected == DESKTOP_STAGE_KI2_STREET ? scale : scale >> 1;
    if (f->sprite_scale_y) {
        sy = (sy * f->sprite_scale_y) >> 12;
    }
    unsigned coefficient = 288;
    if (ki2_has_bridge()) {
        int extra = (int)((uint32_t)f->shadow_height_q8 >> 9) - 16;
        if (extra < 0) {
            extra = 0;
        }
        if (extra > 76) {
            extra = 76;
        }
        coefficient = 196 + (unsigned)extra;
    }
    int32_t floor_offset =
        (int32_t)(((int64_t)f->shadow_height_q8 * ((coefficient * scale) >> 8)) >> 4);
    uint32_t anchor_bits = (uint32_t)f->screen_y_q16 + (uint32_t)floor_offset;
    int32_t anchor_x = f->screen_x_q16, anchor_y;
    memcpy(&anchor_y, &anchor_bits, 4);
    if (ki2_has_props() && c->game->combat.announcer.ultra_mode &&
        f->shadow_height_q8 > 512 * 256) {
        int drawn = ultra_ground_anchor(c, f, mask, sy, &anchor_x, &anchor_y);
        if (drawn >= 0) {
            return drawn;
        }
    }
    if ((ki_stage_is_ki2_projected() && ki2_projected_scene.actor_rig.value[5]) ||
        (ki2_has_bridge() && ki2_bridge.camera.value[5] != (ki2_bridge.camera.value[3] >> 4))) {
        int drawn = projected_ground_anchor(c, f, mask, &anchor_x, &anchor_y, &sx, &sy);
        if (drawn >= 0) {
            return drawn;
        }
    }
    uint16_t *out = p;
    if (!c->bgr) {
        for (unsigned i = 0; i < N; ++i) {
            layered_pixels[i] = ki_fx_bgr(p[i]);
        }
        out = layered_pixels;
    }
    if (selected == DESKTOP_STAGE_KI2_STREET) {
        assert(ki2_street_reflect_raw(out, anchor_x, anchor_y, sx, sy, f->facing, mask, mask_bytes,
                                      colors));
    } else {
        int32_t world_x = ground_light_x(c, f);
        int32_t shear = (int32_t)((uint32_t)((world_x >> 8) - 400) << 8);
        assert(ki2_ground_mask_raw(out, anchor_x, anchor_y, sx, sy, f->facing, shear, mask,
                                   mask_bytes));
    }
    if (!c->bgr) {
        for (unsigned i = 0; i < N; ++i) {
            p[i] = ki_fx_rgba(out[i]);
        }
    }
    return 1;
}

static void ki2_flat_actor_view(KiGame *view) {
    for (unsigned i = 0; i < 2; ++i) {
        KiFighter *f = &view->simulation.fighters[i];
        int32_t point[3] = {f->screen_x_q16, f->screen_y_q16, 0};
        ki_stage_flat_project_point(NULL, f->x_q8, f->elevation_q8, 68608 + f->depth_q8, point);
        if (point[2] > 0) {
            f->screen_x_q16 = point[0] + f->jitter_offset * 65536;
            f->screen_x = f->screen_x_q16 / 65536.0f;
        }
    }
    for (unsigned i = 2; i < 32; ++i) {
        KiEffect *e = &view->effects.actors[i];
        if (!e->type) {
            continue;
        }
        int32_t point[3] = {e->sx, e->sy, 0};
        ki_stage_flat_project_point(NULL, e->x, e->y, e->z, point);
        if (point[2] > 0) {
            e->sx = point[0];
        }
    }
}

int ki_stage_compose_ground(uint16_t *p, const KiGame *g, KiStageActorsDraw actors,
                            KiStageActorsDraw ground, void *context) {
    if (!p || !g || !actors) {
        return 0;
    }
    if (!ki_stage_is_ki2() || !ki2_has_props() || !ground) {
        return ki_stage_compose(p, g, actors, context);
    }
    KiGame view = *g;
    if (selected == DESKTOP_STAGE_KI2_SPACESHIP && ki2_spaceship.draw_active) {
        view = *g;
        view.simulation.camera_y_q8 = 218112 + ki2_spaceship.draw_shake * 256;
        view.simulation.stage_shake = ki2_spaceship.draw_shake;
        for (unsigned i = 0; i < 2; ++i) {
            KiFighter *f = &view.simulation.fighters[i];
            ki_projection_q16(f->x_q8, f->elevation_q8, view.simulation.camera_x_q8,
                              view.simulation.camera_y_q8, &f->screen_x_q16, &f->screen_y_q16);
            f->screen_x_q16 += f->jitter_offset * 65536;
            f->screen_x = f->screen_x_q16 / 65536.0f;
            f->screen_y = f->screen_y_q16 / 65536.0f;
        }
        for (unsigned i = 2; i < 32; ++i) {
            KiEffect *e = &view.effects.actors[i];
            if (!e->type) {
                continue;
            }
            int32_t point[3];
            ki_simulation_project_point(&view.simulation, e->x, e->y, e->z, point);
            e->sx = point[0];
            e->sy = point[1];
            e->scale = point[2] > 0 ? point[2] >> 9 : 0;
        }
        g = &view;
    } else if (selected == DESKTOP_STAGE_KI2_SHIP) {
        /* Original01fd0/02054 moves published actor pixels, not cameraY.
         * Small particles retain their separate projection owner. */
        view = *g;
        uint32_t shift = (uint32_t)(ki2_scenery_ship_bob_value(ki2_ship_phase) * 65536);
        for (unsigned i = 0; i < 2; ++i) {
            KiFighter *f = &view.simulation.fighters[i];
            uint32_t bits = (uint32_t)f->screen_y_q16 - shift;
            memcpy(&f->screen_y_q16, &bits, 4);
            f->screen_y = f->screen_y_q16 / 65536.0f;
        }
        for (unsigned i = 2; i < 32; ++i) {
            if (view.effects.actors[i].type) {
                uint32_t bits = (uint32_t)view.effects.actors[i].sy - shift;
                memcpy(&view.effects.actors[i].sy, &bits, 4);
            }
        }
        g = &view;
    }
    ki2_flat_actor_view(&view);
    g = &view;
    for (unsigned i = 0; i < N; ++i) {
        layered_pixels[i] =
            (unsigned)ki2_unlayered_frame[i * 2] | (unsigned)ki2_unlayered_frame[i * 2 + 1] << 8;
    }
    /* Original028d4 applies the background tint before02934 ground sprites. */
    if (!actors(layered_pixels, g, KI_STAGE_ACTORS_BGR | KI_STAGE_ACTORS_TINT_ONLY, context)) {
        return 0;
    }
    if (selected == DESKTOP_STAGE_KI2_STREET && !ki2_street_reflections(layered_pixels)) {
        return 0;
    }
    if (ki2_has_fire() || selected == DESKTOP_STAGE_KI2_JUNGLE) {
        for (unsigned i = 40; i-- > 2;) {
            if (!ki2_scenery_castle_shadow(layered_pixels, ki2_props.actor[i], &ki2_asset)) {
                return 0;
            }
        }
    }
    if (selected == DESKTOP_STAGE_KI2_MUSEUM) {
        for (unsigned i = 40; i-- > 2;) {
            if (!ki2_scenery_museum_shadow(layered_pixels, ki2_props.actor[i], &ki2_asset)) {
                return 0;
            }
        }
    }
    if (!ground(layered_pixels, g, KI_STAGE_ACTORS_BGR, context)) {
        return 0;
    }
    if (ki2_has_particles() && !ki2_fire_draw(layered_pixels, g, 0)) {
        return 0;
    }
    if (!ki2_prop_draw(layered_pixels, 0)) {
        return 0;
    }
    for (unsigned i = 0; i < N; ++i) {
        p[i] = ki_fx_rgba(layered_pixels[i]);
    }
    return actors(p, g, KI_STAGE_ACTORS_NO_GROUND | KI_STAGE_ACTORS_NO_TINT, context);
}

/* Logs a rejected KI2 projected composition, and saves its state and frame
 * when KI2_DIAGNOSTIC_DIRECTORY names a folder. */
static void ki2_compose_reject(const KiGame *g) {
    const Ki2ProjectedCamera *c = &ki2_projected_scene.camera;
    fprintf(stderr,
            "KI2_COMPOSE_REJECT source=%u tick=%u camera=%d,%d,%d yaw=%d "
            "rig_distance=%d rotation=%d\n",
            ki2_projected_asset.source_id, g->simulation.tick, c->x, c->y, c->z, c->yaw,
            ki2_projected_scene.rig.value[3], ki2_projected_scene.rotation);
    const char *directory = getenv("KI2_DIAGNOSTIC_DIRECTORY");
    if (directory) {
        uint8_t state[KI2_PROJECTED_SCENE_STATE_BYTES];
        char path[4096];
        size_t size = ki2_projected_scene_save(&ki2_projected_scene, &ki2_projected_asset, state,
                                               sizeof state);
        if (size &&
            snprintf(path, sizeof path, "%s/source%u-tick%u.state", directory,
                     ki2_projected_asset.source_id, g->simulation.tick) < (int)sizeof path) {
            FILE *f = fopen(path, "wb");
            if (f) {
                fwrite(state, 1, size, f);
                fclose(f);
            }
        }
        if (snprintf(path, sizeof path, "%s/source%u-tick%u-before.bin", directory,
                     ki2_projected_asset.source_id, g->simulation.tick) < (int)sizeof path) {
            FILE *f = fopen(path, "wb");
            if (f) {
                fwrite(ki2_frame, 1, sizeof ki2_frame, f);
                fclose(f);
            }
        }
    }
}

static int compose_ki2_projected(uint16_t *p, const KiGame *g, KiStageActorsDraw actors,
                                 void *context) {
    ki_stage_tick(g);
    if (!ki2_composed || ki2_composed_tick != g->simulation.tick) {
        ki2_frame_to_layered();
        Ki2ActorDraw draw = {g, actors, context};
        if (!ki2_projected_scene_draw_memory(
                layered_pixels, &ki2_projected_scene, &ki2_projected_asset,
                &ki2_projected_constants, ki2_projected_actors, &draw,
                &ki2_frame_guard[g->simulation.tick & 1], ki2_wall_prefix)) {
            ki2_compose_reject(g);
            return 0;
        }
        ki2_frame_from_layered();
        ki2_composed_tick = g->simulation.tick;
        ki2_composed = 1;
    }
    for (unsigned i = 0; i < N; ++i) {
        p[i] = ki_fx_rgba((unsigned)ki2_frame[i * 2] | (unsigned)ki2_frame[i * 2 + 1] << 8);
    }
    return 1;
}

/* A finished fall draws its own background and overlay around the fighters. */
static int compose_fall(uint16_t *p, const KiGame *g, KiStageActorsDraw actors, void *context) {
    if (!ki_stage_is_projected() ||
        !ki_fall_background(layered_pixels, &fall_asset, &g->simulation.stage_fall_scene) ||
        !actors(layered_pixels, g, 1, context) ||
        !ki_fall_overlay(layered_pixels, &fall_asset, &g->simulation.stage_fall_scene)) {
        return 0;
    }
    for (unsigned i = 0; i < N; ++i) {
        p[i] = ki_fx_rgba(layered_pixels[i]);
    }
    return 1;
}

static int compose_bridge(uint16_t *p, const KiGame *g, KiStageActorsDraw actors, void *context) {
    ki_stage_back(p, g);
    KiGame view = *g;
    /* Bodies, ground masks and effects share the bridge's actor plane.
     * The prior flat projection placed their feet near the front edge. */
    for (unsigned i = 0; i < 2; ++i) {
        KiFighter *f = &view.simulation.fighters[i];
        int32_t point[3] = {0};
        ki_stage_bridge_project_point((void *)g, f->x_q8, f->elevation_q8, 68608 + f->depth_q8,
                                      point);
        if (point[2] <= 0) {
            point[0] = point[1] = -1000 * 65536;
            f->shadow_hidden = true;
            point[2] = 512;
        }
        point[0] += f->jitter_offset * 65536;
        f->screen_x_q16 = point[0];
        f->screen_y_q16 = point[1];
        f->screen_x = point[0] / 65536.f;
        f->screen_y = point[1] / 65536.f;
        f->projection_scale = (unsigned)point[2] >> 9;
    }
    for (unsigned i = 2; i < 32; ++i) {
        KiEffect *e = &view.effects.actors[i];
        if (!e->type) {
            continue;
        }
        int32_t point[3] = {0};
        ki_stage_bridge_project_point((void *)g, e->x, e->y, e->z, point);
        e->sx = point[0];
        e->sy = point[1];
        e->scale = point[2] > 0 ? point[2] >> 9 : 0;
    }
    return actors(p, &view, 0, context);
}

static int compose_castle_rooftop(uint16_t *p, const KiGame *g, KiStageActorsDraw actors,
                                  void *context, bool actors_behind_roof) {
    const KiProjectedScene6 *z = &g->projected_scene6;
    if (g->simulation.stage != KI1_STAGE_CASTLE_ROOFTOP || !ki_projected_scene6_valid(z, 1) ||
        !ki_projected_flash_valid(&g->projected_flash)) {
        return 0;
    }
    KiProjectedScene scene = {.point_count = KI_CASTLE_ROOFTOP_STATIC_POINTS};
    KiProjectedDrawState state;
    KiProjectedDrawStats stats = {0};
    memcpy(scene.world, z->world, sizeof z->world);
    memcpy(scene.projected, z->projected, sizeof z->projected);
    for (unsigned i = 0; i < N; ++i) {
        layered_pixels[i] = ki_fx_bgr(p[i]);
    }
    if (g->projected_flash.draw_level == 10) {
        if (!ki_projected_flash_draw(layered_pixels, 10) ||
            !actors(layered_pixels, g, 1, context)) {
            return 0;
        }
    } else {
        if (!ki_projected_screen6_background(layered_pixels, &projected_screen6, &z->screen) ||
            !ki_projected_screen6_overlay(layered_pixels, &projected_screen6, &z->screen) ||
            (actors_behind_roof && !actors(layered_pixels, g, KI_STAGE_ACTORS_BGR, context))) {
            return 0;
        }
        ki_projected_draw_state_init(&state, &projected_draw);
        ki_projected_draw_begin(&state, &projected_draw);
        const KiProjectedDrawNode *root = &projected_draw.node[projected_draw.root[3]];
        for (unsigned i = 0; i < 9; ++i) {
            state.order[root->first + i] = projected_draw.link[root->first + z->order[i]];
        }
        KiProjectedDrawView view = {.palette = (const uint16_t (*)[16])projected_palette8,
                                    .palette_count = 20,
                                    .palette_stride = 64,
                                    .palette_sizes = palette8_sizes,
                                    .palette7 = &projected_palette7_memory};
        memcpy(view.origin, g->simulation.projected_motion.origin, sizeof view.origin);
        unsigned order[4];
        rooftop_order(g, order);
        Mixed6 mixed = {g, actors, context, &scene, actors_behind_roof};
        for (unsigned i = 0; i < 4; ++i) {
            if (!ki_projected_draw_root6(layered_pixels, &projected_draw, &state, &scene, &view,
                                         &projected_materials, projected_sprites7, z->actor_scale,
                                         mixed6_actors, &mixed, order[i], &stats)) {
                return 0;
            }
        }
        if ((actors_behind_roof &&
             !actors(layered_pixels, g, KI_STAGE_ACTORS_BGR | KI_PROJECTED_ACTORS_FALL_VICTIM,
                     context)) ||
            !ki_projected_flash_draw(layered_pixels, g->projected_flash.draw_level)) {
            return 0;
        }
    }
    for (unsigned i = 0; i < N; ++i) {
        p[i] = ki_fx_rgba(layered_pixels[i]);
    }
    return 1;
}

int ki_stage_compose(uint16_t *p, const KiGame *g, KiStageActorsDraw actors, void *context) {
    if (!p || !g || !actors) {
        return 0;
    }
    if (ki_stage_is_ki2_projected()) {
        return compose_ki2_projected(p, g, actors, context);
    }
    if (g->simulation.stage_fall_scene.disabled) {
        return compose_fall(p, g, actors, context);
    }
    if (ki2_has_bridge()) {
        return compose_bridge(p, g, actors, context);
    }
    if (!g->simulation.stage_fall_ticks && (is_chicago_rooftop() || is_desert_rooftop())) {
        unsigned order[4];
        rooftop_order(g, order);
        if (order[3] != 3) {
            return is_chicago_rooftop() ? compose_chicago_rooftop(p, g, actors, context)
                                        : desert_rooftop_back(p, g, actors, context);
        }
    }
    if (is_chicago_rooftop() && g->simulation.stage_fall_ticks) {
        return compose_chicago_rooftop(p, g, actors, context);
    }
    /* Below the deck, paint the fighters before geometry and redraw the victim in front. */
    bool actors_behind_deck = ki_projected_fall_below_deck(
        g->simulation.stage_fall_ticks, g->simulation.projected_motion.origin[1]);
    if (is_castle_rooftop()) {
        return compose_castle_rooftop(p, g, actors, context, actors_behind_deck);
    }
    if (actors_behind_deck) {
        if (is_desert_rooftop()) {
            return desert_rooftop_back(p, g, actors, context) &&
                   actors(p, g, KI_PROJECTED_ACTORS_FALL_VICTIM, context);
        }
        if (g->simulation.stage == KI1_STAGE_SKY_PLATFORM) {
            return sky_platform_back(p, g, actors, context) &&
                   actors(p, g, KI_PROJECTED_ACTORS_FALL_VICTIM, context);
        }
    }
    ki_stage_back(p, g);
    return actors(p, g, 0, context);
}

int ki_stage_compose_wide(uint16_t *p, const KiGame *g, KiStageActorsDraw actors, void *context) {
    if (!p || !g || !actors || !ki_stage_supports_wide()) {
        return 0;
    }
    ki_stage_back(p, g);
    if (!ki_stage_wide_center(p, ki_stage_scroll(g->simulation.camera_x_q8),
                              (g->simulation.camera_y_q8 - 218112) / 256)) {
        return 0;
    }
    return actors(p, g, 0, context);
}

static unsigned hash(const uint16_t *p) {
    unsigned h = 2166136261u;
    for (unsigned i = 0; i < N; ++i) {
        h = (h ^ (p[i] >> 8)) * 16777619u;
        h = (h ^ (p[i] & 255)) * 16777619u;
    }
    return h;
}

void ki_stage_check(void) {
    if (ki_stage_is_ki2()) {
        if (ki_stage_is_ki2_projected()) {
            printf("KI2_PROJECTED_CHECK key=%s source=%u vertices=%u polygons=%u objects=%u\n",
                   ki_stage_key(), ki2_projected_asset.source_id, ki2_projected_asset.vertex_count,
                   ki2_projected_asset.polygon_count, ki2_projected_asset.object_count);
            return;
        }
        Ki2StageState state;
        ki2_stage_state_init(&state, ki2_mode);
        uint8_t image[N * 2] = {0};
        assert(ki2_stage_draw(&ki2_asset, &state, 392, 0, 0, image));
        printf("KI2_STAGE_CHECK key=%s source_mode=%u pixels=76800\n", ki_stage_key(), ki2_mode);
        return;
    }
    if (is_castle_rooftop()) {
        printf("Storm arena verify original=6 runtime=6 bytes=%llu points=%u world_mode=1 "
               "world_objects=8 mixed_sort=9 sprites=4 lightning=owned\n",
               (unsigned long long)projected_asset.bytes, projected_asset.point_count);
        return;
    }
    if (is_chicago_rooftop()) {
        printf(
            "Moonlit roof verify original=7 runtime=6 bytes=%llu points=%u edges=%u world_mode=0 "
            "sprites=4 actor_tail=1 overlays=8\n",
            (unsigned long long)projected_asset.bytes, projected_asset.point_count,
            projected_draw.edge_count);
        return;
    }
    if (is_desert_rooftop()) {
        printf(
            "Sunset arena verify original=8 runtime=6 bytes=%llu points=%u edges=%u owned_sort=8 "
            "actor_tail=1 overlays=3 world_objects=4\n",
            (unsigned long long)projected_asset.bytes, projected_asset.point_count,
            projected_draw.edge_count);
        return;
    }
    if (ki_stage_is_projected()) {
        printf("Sky arena verify original=9 runtime=6 bytes=%llu points=%u edges=%u stable_order=1 "
               "actor_tail=1 sky=50\n",
               (unsigned long long)projected_asset.bytes, projected_asset.point_count,
               projected_draw.edge_count);
        return;
    }
    if (ki_stage_is_layered()) {
        printf("%s verify original=%u mode=%u bytes=%llu sky=%d cadence=%d objects=4 clouds=6\n",
               stages[selected].label, layered_initial.original_stage, layered_initial.mode,
               (unsigned long long)layered_asset.bytes, layered_asset.fields[9],
               layered_asset.fields[10]);
        return;
    }
    const unsigned frames[] = {0,
                               1,
                               frame_count / 4,
                               frame_count / 2,
                               frame_count * 3 / 4,
                               frame_count - 2,
                               frame_count - 1};
    for (unsigned i = 0; i < 7; ++i) {
        unsigned f = frames[i];
        decode(f);
        printf("%s verify frame=%u raw=%08x half=%08x\n", stages[selected].label, f, hash(raw),
               hash(half));
        if (f < motion_count) {
            for (unsigned fraction = 1; fraction < 8; ++fraction) {
                prepare(f * 8 + fraction);
                printf("%s verify scroll=%u warped=%08x\n", stages[selected].label,
                       f * 8 + fraction, hash(warped));
            }
        }
    }
    if (stages[selected].guard_last_view) {
        /* Actual maximum from the accepted original ordinary zero-skew trace. */
        unsigned scroll = ki_stage_scroll(191993);
        prepare(scroll);
        printf("%s verify camera=191993 mapped=%u warped=%08x\n", stages[selected].label, scroll,
               hash(warped));
    }
    unsigned limit = motion_count * 8;
    const unsigned boundaries[] = {0, 1, limit - 1, limit, limit + 1, limit * 2 - 1, limit * 2};
    for (unsigned i = 0; i < sizeof(boundaries) / sizeof(*boundaries); ++i) {
        unsigned input = boundaries[i];
        prepare(input);
        printf("%s verify boundary=%u mapped=%u warped=%08x\n", stages[selected].label, input,
               normalized(input), hash(warped));
        int camera = (int)(input * stages[selected].divisor + stages[selected].divisor - 1);
        unsigned scroll = ki_stage_scroll(camera);
        prepare(scroll);
        printf("%s verify camera=%d mapped=%u warped=%08x\n", stages[selected].label, camera,
               scroll, hash(warped));
    }
    if (stages[selected].wrap) {
        const int cameras[] = {-1, -(int)stages[selected].divisor,
                               -(int)(stages[selected].divisor * limit) - 1, (-2147483647 - 1)};
        for (unsigned i = 0; i < sizeof(cameras) / sizeof(*cameras); ++i) {
            unsigned scroll = ki_stage_scroll(cameras[i]);
            prepare(scroll);
            printf("%s verify camera=%d mapped=%u warped=%08x\n", stages[selected].label,
                   cameras[i], scroll, hash(warped));
        }
    }
}
