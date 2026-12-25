#pragma once
#include "ki2_stage.h"
#include "core/render/layered_projection.h"

/* KI2 Jago/runtime5's owned rope bridge, distinct from KI1 Canyon constants.
 * Host scene state must retain every node, projected point and water clock. */
typedef struct {
    const Ki2StageAsset *source;
    uint16_t water_palette[32];
} Ki2LayeredAsset;

typedef struct {
    KiLayeredMesh mesh;
    int32_t projected[45][3];
    KiLayeredCamera camera;
    uint32_t water_tick;
    unsigned initialized;
    float actor_ground[50]; /* Prior spring surface used by this actor pass. */
} Ki2LayeredStage;

int ki2_layered_asset_open(Ki2LayeredAsset *asset, const Ki2StageAsset *source, const uint8_t *data,
                           size_t bytes);

void ki2_layered_stage_reset(Ki2LayeredStage *state);
void ki2_layered_stage_tick(Ki2LayeredStage *state, const KiLayeredCamera *camera,
                            const int32_t actor_x_q16[2], const int32_t actor_air[2],
                            unsigned alternate_weight);
/* Recover original raw actor X for the bridge spring from its visible anchor.
 * This host-only adapter requires the runtime5 zero-yaw rig. Ground uses the
 * source actor's +0c coordinate (native planar ground is zero). */
int ki2_layered_stage_weight_x(const KiLayeredCamera *, int32_t screen_x_q16, int32_t ground,
                               int32_t *world_x);
void ki2_layered_stage_project(Ki2LayeredStage *state, const KiLayeredCamera *camera);
int ki2_layered_stage_back(uint16_t pixels[320 * 240], const Ki2LayeredAsset *asset,
                           Ki2LayeredStage *state);
int ki2_layered_stage_front(uint16_t pixels[320 * 240], const Ki2LayeredAsset *asset,
                            const Ki2LayeredStage *state);

/* KI2 runtime5 camera017d4..01e58. The source shake owner advances before
 * this input is supplied; pan is the retained7a78 value. */
int ki2_layered_camera_advance(KiLayeredCamera *, const KiLayeredCameraInput *, int32_t pan,
                               int32_t *target, int32_t *step);

/* Original1ebc..1ef4 actor basis followed by the runtime5 projector. */
void ki2_layered_stage_actor_point(const KiLayeredCamera *, int32_t raw_x, int32_t elevation,
                                   int32_t depth, int32_t out[3]);

/* Rigid host-to-Bridge world translation. Camera motion must not change an
 * idle fighter's bridge position; host_camera is retained for API compatibility. */
int32_t ki2_layered_host_x(int32_t x, int32_t host_camera);
void ki2_layered_stage_reweight(Ki2LayeredStage *, const int32_t x[2], const int32_t air[2],
                                unsigned alternate);

/* Original0f90c: node-field heights, signed interpolation and rock endpoints. */
int32_t ki2_layered_ground(const float heights[50], int32_t x, unsigned alternate);
