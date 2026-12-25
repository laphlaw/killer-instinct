#pragma once
#include "ki2_scenery_particles.h"

enum {
    KI2_SCENERY_ACTORS = 40,
    KI2_SCENERY_ACTOR_BYTES = 256,
    KI2_SCENERY_PROP_ASSET_BYTES = 32 + 1820 + 9216 + 16 + 32768
};

typedef struct {
    Ki2StageAsset constructors, scripts;
    const uint8_t *palette_mask, *palettes;
    Ki2StageAsset weather_art;
} Ki2SceneryPropAsset;

typedef struct {
    uint8_t actor[KI2_SCENERY_ACTORS][KI2_SCENERY_ACTOR_BYTES];
    uint8_t order[KI2_SCENERY_ACTORS];
    unsigned count, slot;
} Ki2SceneryProps;

/* Original08a30 scans slots2..39, then clears/returns record40 when full.
 * Record40 is outside the update/projection loops. Birth owners still execute
 * their initialization and random calls against a disposable scratch record. */
static inline uint8_t *ki2_scenery_birth_record(Ki2SceneryProps *s,
                                                uint8_t scratch[KI2_SCENERY_ACTOR_BYTES]) {
    for (unsigned i = 2; i < KI2_SCENERY_ACTORS; ++i) {
        if (!s->actor[i][0]) {
            return s->actor[i];
        }
    }
    return scratch;
}

/* Original01a2c..01a6c and01d40..01da8 flat-camera X publication.
 * Inputs are original raw Q8 world X and the current signed/unsigned bounds;
 * pan is the independent original7a78 offset. No host mapping is implied. */
void ki2_scenery_flat_camera_x(int32_t fighter0, int32_t fighter1, int16_t lower, uint16_t upper,
                               int32_t pan, int32_t *camera, int32_t *target, int32_t *velocity);

typedef struct {
    int32_t initial_x;
    int16_t lower;
    uint16_t upper;
} Ki2FlatCameraProfile;

/* Initial15ba0..15bc0 midpoint and16b9c limits. Destruction can change the
 * limits later; this returns the unbroken profile for the seven flat stages. */
int ki2_scenery_flat_camera_profile(const Ki2SceneryPropAsset *, unsigned, Ki2FlatCameraProfile *);

typedef struct {
    uint32_t rate; /* Original EA28 supplied by the caller's phase. */
    uint16_t trigger, left_limit, right_limit;
    uint8_t broken;
} Ki2SceneryDestruction;

/* Original Frozen078b4..079d8 shared globals: the tenth valid contact starts
 * a mode0 flash, shake pattern4/index0 and the sequence74 falling route. */
typedef struct {
    uint16_t trigger, shake;
    uint8_t broken;
} Ki2ScenerySpaceship;
struct Ki2SceneryDebrisAsset;
struct Ki2SceneryWeatherAsset;

typedef struct {
    /* Source fighter actor records are borrowed only during the update. The host
     * explicitly maps KI1 presentation coordinates/attack publication here. */
    const uint8_t *fighter[2];
    uint8_t attack_life[2], attack_class[2];
    unsigned collision_disabled;
    uint8_t intro;
    /* Optional full type33 owner. Without it, only the legacy ambient branch is
     * represented; live destruction integration must publish all these inputs. */
    Ki2SceneryDestruction *destruction;
    const struct Ki2SceneryDebrisAsset *debris;
    Ki2SceneryRandom random;
    void *random_context;
    /* Ambient profile disables contact/destruction. Weather, temporary glows and
     * Stone fire emissions have explicit independent owner inputs below. */
    unsigned ambient_only;
    const struct Ki2SceneryWeatherAsset *weather;
    uint32_t frame;
    unsigned secondary_glows;
    uint32_t rate; /* Original EA28 for temporary type27 glow construction. */
    unsigned stone_fire;
    unsigned stone_bodies;    /* Original07d18 progressive Stone body damage. */
    unsigned street_signs;    /* Original linked sequence91/90 to99 sign breaks. */
    unsigned street_bodies;   /* Original07ffc type43 two-contact body damage. */
    unsigned hanging_effects; /* Original Jungle sequence84 contact/shake/shedding. */
    Ki2SceneryParticles *particles;
    /* Original Street actor2/sequence88 contact-to-emitter route. Explicit opt-in
     * keeps other type23 destruction and neighboring-sign branches unsupported. */
    unsigned street_emitter;
    Ki2ScenerySpaceship *spaceship;
    /* Original EA18 counter for Jungle07c94, Stone07d18, Street07aec or Ship074b0. */
    uint8_t *break_count;
    /* Original05b68/05b74 selector, published in update order, never on draw. */
    void (*sound)(void *, unsigned selector);
    void *sound_context;
} Ki2SceneryContact;

int ki2_scenery_prop_asset_open(Ki2SceneryPropAsset *, const uint8_t *, size_t);
int ki2_scenery_props_reset(Ki2SceneryProps *, const Ki2SceneryPropAsset *, unsigned slot);
/* Original0a034 uses the caller's sequence without storing actor56. */
int ki2_scenery_prop_sequence_init(uint8_t actor[256], const Ki2SceneryPropAsset *,
                                   unsigned sequence);
/* Validate a stored PC against reachable immutable frame boundaries, returning
 * script-written actor bytes and the largest literal frame for save validation. */
int ki2_scenery_prop_script_info(const Ki2SceneryPropAsset *, unsigned sequence, uint32_t pc,
                                 uint8_t writable[256], unsigned *max_frame);
/* Original01bd0..01c40, active Ship bob owner; phase is retained across resets. */
int ki2_scenery_ship_bob(uint32_t *phase);
int ki2_scenery_ship_bob_value(uint32_t phase);
/* Original08530, including 16-bit velocity stores and word clears on clamps. */
unsigned ki2_scenery_prop_sway(uint8_t actor[256], int force, int acceleration);
/* Original07248. The return is fighter0/1, or -1 for no contact. */
int ki2_scenery_prop_contact(uint8_t actor[256], const Ki2SceneryContact *, uint32_t box,
                             unsigned flags, int32_t reach);
/* One original actor update, including the09f9c painter rank change. This API
 * supports type17 break animation, type32/type35/type36/type2c sway and
 * ambient type23/type33 branches. Sound/global events are separate host owners.
 * Type29 covers ordinary Castle/Museum debris and the opt-in Stonehenge subtype0
 * fireball owner; other Stone landing variants remain unsupported.
 * Type2f covers Stone's post-landing burst animation and packed scale lifecycle.
 * Unsupported source branches return0 instead of inventing an animation. */
/* Original077e8..0782c: first-free temporary flare body; full-pool spill
 * completes construction in a disposable record outside the visible pool. */
int ki2_scenery_glow_spawn(Ki2SceneryProps *, const Ki2SceneryPropAsset *, unsigned parent,
                           uint32_t rate);
int ki2_scenery_prop_step(Ki2SceneryProps *, const Ki2SceneryPropAsset *, unsigned index,
                          const Ki2SceneryContact *);
void ki2_scenery_prop_project(uint8_t actor[256], const KiLayeredCamera *);
/* Original01fd0/02054 publishes actor Y minus the current Ship bob in pixels. */
void ki2_scenery_prop_project_bob(uint8_t *, const KiLayeredCamera *, int bob);
/* Flat-camera host adapter: choose the nearest original raw Q8 world X for a
 * displayed Q16 anchor at the supplied source depth/elevation. Uses the source
 * projector and rejects unsupported yaw, near-plane or out-of-domain inputs;
 * does not change native fighter physics. */
int ki2_scenery_world_x(const KiLayeredCamera *, int32_t screen_x, int32_t depth, int32_t elevation,
                        int32_t *out);
int ki2_scenery_prop_draw(uint16_t pixels[76800], const uint8_t actor[256], const Ki2StageAsset *,
                          const Ki2SceneryPropAsset *, const Ki2SceneryParticleAsset *);

/* Original Street02958 shadow prepass: six source-enabled initial props are
 * reflected vertically with the original height offset and uniform half blend.
 * Pure draw; no additional actors, clocks or random input. */
int ki2_scenery_street_reflection(uint16_t pixels[76800], const uint8_t actor[256],
                                  const Ki2StageAsset *, const Ki2SceneryPropAsset *,
                                  const Ki2SceneryParticleAsset *);

/* Original Castle02958 prepass for the grounded type32 rack and type29
 * destruction bodies with source relative-height offsets and either facing. */
int ki2_scenery_castle_shadow(uint16_t pixels[76800], const uint8_t actor[256],
                              const Ki2StageAsset *);
/* Same original30 prepass for Museum's type29 effect bodies, whose relative
 * height98 remains0; supports both original facing directions. */
int ki2_scenery_museum_shadow(uint16_t pixels[76800], const uint8_t actor[256],
                              const Ki2StageAsset *);

/* Original90 half-color ground reflection for a borrowed body sprite. BGR555. */
int ki2_street_reflect_raw(uint16_t pixels[76800], int32_t x_q16, int32_t y_q16, unsigned scale_x,
                           unsigned scale_y, int facing, const uint8_t *raw, size_t bytes,
                           const uint16_t palette[128]);

/* Original30 grounded mask. Y scale is the already-halved prepass input. */
int ki2_ground_mask_raw(uint16_t pixels[76800], int32_t x_q16, int32_t y_q16, unsigned scale_x,
                        unsigned scale_y, int facing, int32_t shear, const uint8_t *raw,
                        size_t bytes);
