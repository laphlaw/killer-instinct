/* Original stage5 mesh d3ac/d4cc/d390 and projection19f44. Native values only;
 * captured RAM is confined to the verifier adapter. No renderer mutations. */
#include "runtime/layered_stage.h"
#include <assert.h>
#include <math.h>
#include <string.h>

void ki_layered_camera_reset(KiLayeredCamera *c) {
    ki_layered_camera_reset_state(c);
}

void ki_layered_camera_tick(KiLayeredCameraRig *r, const KiLayeredCameraInput *in) {
    ki_layered_camera_tick_state(r, in);
}

void ki_layered_advance_objects(KiLayeredObject *o, unsigned n) {
    ki_layered_objects_tick(o, n);
}

void ki_layered_advance_clouds(KiLayeredCloud *c, unsigned n, unsigned disable) {
    ki_layered_clouds_tick(c, n, disable);
}

void ki_layered_project(const KiLayeredCamera *c, const float v[45][3], int32_t out[45][3]) {
    unsigned count = (uint16_t)c->value[12];
    assert(count > 0 && count <= 45);
    ki_layered_project_count(c, v, out, count);
}

void ki_layered_mesh_reset(KiLayeredMesh *m, float depth) {
    ki_layered_mesh_reset_state(m, depth);
}

void ki_layered_mesh_tick(KiLayeredMesh *m, unsigned mode, const int32_t x[2],
                          const int32_t air[2]) {
    ki_layered_mesh_tick_state(m, mode, x, air);
}
