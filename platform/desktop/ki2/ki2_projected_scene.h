#ifndef KI2_PROJECTED_SCENE_H
#define KI2_PROJECTED_SCENE_H
#include "ki2_projected_objects.h"
#include "ki2_launch_camera.h"
#include "core/render/layered_projection.h"

/* Camera1eef0 inputs. world is the original Q16 conversion of actor float
 * positions; separation is original887f56b4. host maps KI1 physics explicitly. */
/* Optional launch owner transfers the KI1 Cinder height response. */
typedef struct {
    int32_t world[2][3], separation;
    int32_t shake;
    unsigned hold_target, active, camera_mode, high_launch;
    Ki2LaunchCamera *launch;
    bool snap;
} Ki2ProjectedInput;

/* Original1c2f8/00fc4: raw X/Z distance, float arithmetic and nearest rounding.
 * Distances below3000 leave the original retained distance unchanged. */
int32_t ki2_projected_fighter_distance(const int32_t raw[2][2], int32_t retained);

typedef struct {
    KiLayeredCamera rig, actor_rig;
    Ki2ProjectedCamera camera;
    Ki2ProjectedBackdrop backdrop;
    Ki2ProjectedObjects objects;
    int32_t target[3], rotation, flip, heading, angular_velocity, rotation_mod, bob;
    uint16_t bob_phase;
    uint8_t entrance, initialized;
} Ki2ProjectedScene;

/* Recover source1eef0 using supplied prior camera-vector float owner. This
 * boundary is public for original fixture comparison; normal step derives it. */
void ki2_projected_camera_vector(const KiLayeredCamera *, float out[3]);
int ki2_projected_camera_advance(Ki2ProjectedScene *, const Ki2ProjectedAsset *,
                                 const Ki2ProjectedConstants *, const Ki2ProjectedInput *,
                                 const float prior_vector[3]);
/* Source shared reset preserves the Dock bob phase/value and opening counter. */
void ki2_projected_scene_reset(Ki2ProjectedScene *, const Ki2ProjectedAsset *,
                               const Ki2ProjectedConstants *);
int ki2_projected_scene_step(Ki2ProjectedScene *, const Ki2ProjectedAsset *,
                             const Ki2ProjectedConstants *, const Ki2ProjectedInput *);
/* Pure draw. The actor callback receives the source painter boundary. */
int ki2_projected_scene_draw_memory(uint16_t pixels[76800], const Ki2ProjectedScene *,
                                    const Ki2ProjectedAsset *, const Ki2ProjectedConstants *,
                                    int (*actors)(uint16_t *, void *), void *,
                                    Ki2ProjectedFrameGuard *, int32_t wall_prefix[3]);
int ki2_projected_scene_draw_retained(uint16_t pixels[76800], const Ki2ProjectedScene *,
                                      const Ki2ProjectedAsset *, const Ki2ProjectedConstants *,
                                      int (*actors)(uint16_t *, void *), void *,
                                      Ki2ProjectedFrameGuard *);
int ki2_projected_scene_draw(uint16_t pixels[76800], const Ki2ProjectedScene *,
                             const Ki2ProjectedAsset *, const Ki2ProjectedConstants *,
                             int (*actors)(uint16_t *, void *), void *);
#endif
