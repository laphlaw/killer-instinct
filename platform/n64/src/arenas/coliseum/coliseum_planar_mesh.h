#pragma once

typedef struct {
    float x, y;
} KiColiseumMeshForce;

static inline float coliseum_mesh_planar_force(float distance) {
    return distance < 0.093f ? 0.0f : (distance - 0.093f) / 0.093f;
}

static inline KiColiseumMeshForce coliseum_mesh_anchor_force(const float *origin,
                                                             const float *other) {
    float dx = other[5] - origin[5];
    float dy = other[6] - origin[6];
    const float length = sqrtf(dx * dx + dy * dy);
    if (length < origin[7]) {
        return (KiColiseumMeshForce){0};
    }
    dx /= length;
    dy /= length;
    float force = (length - origin[7]) / origin[7];
    force *= origin[8];
    return (KiColiseumMeshForce){dx * force, dy * force};
}

static bool ki_n64_coliseum_planar_mesh(KiLayeredMesh *mesh, const int32_t ax[2],
                                        const int32_t air[2]) {
    unsigned mode;
    __asm__ volatile("cfc1 %0,$31" : "=r"(mode));
    /* Admit round-to-nearest with floating-point traps disabled. */
    if (mode & 0x0f83u) {
        return false;
    }
    for (unsigned i = 5; i < 45; ++i) {
        const float *node = mesh->node[i];
        if (node[1] != 3.0f || node[7] != 0.093f || node[8] != 1.0f ||
            !(node[0] >= -4.0f && node[0] <= 4.0f)) {
            return false;
        }
        if (i < 44) {
            const float delta = mesh->node[i + 1][0] - node[0];
            if (!(delta >= 0.03125f && delta <= 0.25f)) {
                return false;
            }
        }
    }
    for (unsigned i = 4; i < 46; ++i) {
        mesh->node[i][5] = mesh->node[i][0];
        mesh->node[i][6] = mesh->node[i][1];
    }
    /* For the guarded normal positive distances, sqrtf(dx*dx) rounds
     * back to abs(dx). The opposite direction therefore has the same
     * spring force with inverted sign, and both vertical terms are zero. */
    float prior_force = 0.0f;
    for (unsigned i = 5; i < 45; ++i) {
        float *node = mesh->node[i];
        const KiColiseumMeshForce right =
            i == 44 ? coliseum_mesh_anchor_force(node, mesh->node[45])
                    : (KiColiseumMeshForce){
                          coliseum_mesh_planar_force(mesh->node[i + 1][5] - node[5]), 0.0f};
        const KiColiseumMeshForce left = i == 5 ? coliseum_mesh_anchor_force(node, mesh->node[4])
                                                : (KiColiseumMeshForce){-prior_force, 0.0f};
        prior_force = right.x;

        float fx = 0.0f, fy = 0.0f;
        fx += right.x;
        fy += right.y;
        fx += left.x;
        fy += left.y;
        fy -= node[10];
        node[10] = 0.0f;
        fx /= node[4];
        fy /= node[4];
        fy -= node[4];
        fx *= 0.036666665226221085f;
        fy *= 0.036666665226221085f;
        fx = node[2] + fx;
        fy = node[3] + fy;
        fx -= fx * 0.08f;
        fy -= fy * 0.08f;
        node[2] = fx;
        node[3] = fy;
        node[0] += fx * 0.036666665226221085f;
        node[1] = 3.0f;
    }
    for (unsigned i = 5; i < 45; ++i) {
        const float *node = mesh->node[i];
        float y = node[1];
        for (unsigned p = 0; p < 2; ++p) {
            if (!air[p]) {
                float distance = (float)ax[p] / 65536.0f - node[0];
                float weight = 0.2f - fabsf(distance);
                if (weight >= 0.0f) {
                    y -= weight / 16.0f;
                }
            }
        }
        mesh->vertex[i][0] = node[0];
        mesh->vertex[i][1] = y;
        mesh->vertex[i][2] = 1.0f;
    }
    return true;
}
