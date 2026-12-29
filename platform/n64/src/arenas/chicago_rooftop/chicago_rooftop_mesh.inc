enum {
    CHICAGO_ROOFTOP_T3D_QUADS = 512,
    CHICAGO_ROOFTOP_T3D_BATCHES = 96,
    CHICAGO_ROOFTOP_T3D_SOLIDS = 11
};

typedef struct {
    T3DVertPacked verts[2 * CHICAGO_ROOFTOP_T3D_QUADS];
    ChicagoRooftopT3dBatch batches[CHICAGO_ROOFTOP_T3D_BATCHES];
    uint16_t solids[CHICAGO_ROOFTOP_T3D_SOLIDS];
    uint16_t primitive[CHICAGO_ROOFTOP_T3D_QUADS], branches[64], sprite_order[4];
    unsigned count, solid_count, quad_count, branch_count, phase;
    uint64_t order;
    bool rank_ready, tiles_ready;
    _Alignas(16) uint16_t shade_tile[5 + CHICAGO_ROOFTOP_T3D_SOLIDS][128];
    _Alignas(16) T3DMat4FP view_matrices[10];
} ChicagoRooftopT3dMesh;

_Static_assert(sizeof(ChicagoRooftopT3dMesh) <= 65536 - 15,
               "Moonlit mesh exceeds the planner workspace");

typedef struct {
    float x, y, z, s, t;
} ChicagoRooftopT3dVertex;

typedef struct {
    ChicagoRooftopT3dMesh *mesh;
    const KiProjectedDrawAsset *graph;
    const KiProjectedScene7 *scene;
    unsigned counts[CHICAGO_ROOFTOP_T3D_BATCHES];
    bool write;
} ChicagoRooftopMeshBuilder;

static unsigned chicago_rooftop_batch_key(unsigned kind, unsigned material, unsigned side,
                                          bool repeat, bool roof) {
    return ((unsigned)roof << 16) | (kind << 14) | (material << 4) | (side << 1) | repeat;
}

static unsigned chicago_rooftop_mesh_solid(ChicagoRooftopT3dMesh *mesh, uint16_t color) {
    for (unsigned i = 0; i < mesh->solid_count; ++i) {
        if (mesh->solids[i] == color) {
            return i;
        }
    }
    if (mesh->solid_count == CHICAGO_ROOFTOP_T3D_SOLIDS) {
        return ~0u;
    }
    const unsigned i = mesh->solid_count++;
    mesh->solids[i] = color;
    return i;
}

static bool chicago_rooftop_mesh_write(ChicagoRooftopMeshBuilder *b, unsigned key,
                                       unsigned primitive, const KiProjectedDrawGroup *group,
                                       const ChicagoRooftopT3dVertex q[4]) {
    unsigned i = 0;
    ChicagoRooftopT3dMesh *mesh = b->mesh;
    for (; i < mesh->count; ++i) {
        if (mesh->batches[i].key == key) {
            break;
        }
    }
    if (i == mesh->count) {
        if (b->write || mesh->count == CHICAGO_ROOFTOP_T3D_BATCHES) {
            return false;
        }
        ++mesh->count;
        mesh->batches[i] = (ChicagoRooftopT3dBatch){.key = key,
                                                    .kind = (key >> 14) & 3u,
                                                    .material = (key >> 4) & 1023u,
                                                    .repeat = key & 1u};
    }
    ChicagoRooftopT3dBatch *batch = mesh->batches + i;
    if (!b->write) {
        int axis = 0;
        float bound = 0;
        if (!group->two_sided) {
            for (unsigned k = 0; k < 3; ++k) {
                const float coeff = group->plane[k];
                if (coeff == 0) {
                    continue;
                }
                if (axis) {
                    axis = 0;
                    break;
                }
                axis = coeff > 0 ? (int)k + 1 : -((int)k + 1);
                bound = -group->plane[3] / fabsf(coeff) + .002f;
            }
        }
        if (!batch->count) {
            batch->axis = axis;
            batch->bound = bound;
        } else if (axis != batch->axis) {
            batch->axis = 0;
        } else if (bound > batch->bound) {
            batch->bound = bound;
        }
        ++batch->count;
        return true;
    }
    if (b->counts[i] >= batch->count) {
        return false;
    }
    const unsigned ordinal = batch->first + b->counts[i]++;
    mesh->primitive[ordinal] = primitive;
    T3DVertPacked *out = mesh->verts + 2 * ordinal;
    memset(out, 0, 2 * sizeof(*out));
    static const unsigned order[4] = {1, 2, 0, 3};
    for (unsigned j = 0; j < 4; ++j) {
        const ChicagoRooftopT3dVertex *v = q + order[j];
        const float value[3] = {v->x, v->y, v->z};
        int16_t *pos = j & 1 ? out[j / 2].posB : out[j / 2].posA;
        int16_t *st = j & 1 ? out[j / 2].stB : out[j / 2].stA;
        for (unsigned k = 0; k < 3; ++k) {
            if (fabsf(value[k]) > 20) {
                return false;
            }
            pos[k] = lrintf(value[k] * CHICAGO_WORLD_SCALE);
            const float point = pos[k] / (float)CHICAGO_WORLD_SCALE;
            if (point < batch->center[k]) {
                batch->center[k] = point;
            }
            if (point > batch->extent[k]) {
                batch->extent[k] = point;
            }
        }
        st[0] = lrintf(v->s * 32.f);
        st[1] = lrintf(v->t * 32.f);
        if (j & 1) {
            out[j / 2].rgbaB = ~0u;
        } else {
            out[j / 2].rgbaA = ~0u;
        }
    }
    return true;
}

static bool chicago_rooftop_mesh_quad(ChicagoRooftopMeshBuilder *b, unsigned primitive,
                                      unsigned root, const KiProjectedDrawGroup *group) {
    const KiProjectedDrawPrimitive *p = b->graph->primitive + primitive;
    unsigned kind = p->kind, material = p->palette;
    if (kind == 0) {
        if (p->gate) {
            return true;
        }
        material = chicago_rooftop_mesh_solid(b->mesh, material);
        if (material == ~0u) {
            return false;
        }
    }
    if (group->two_sided) {
        return false;
    }
    if (kind > 2 || (kind == 1 && material >= 8) ||
        (kind == 2 && material != 3 && material != 4 && material != 5 && material != 6 &&
         material != 20)) {
        return false;
    }
    const bool repeat = root == 1 && (kind != 2 || material == 5);
    ChicagoRooftopT3dVertex v[4];
    float x = 0, z = 0;
    for (unsigned i = 0; i < 4; ++i) {
        if (p->point[i] >= KI_CHICAGO_ROOFTOP_POINTS) {
            return false;
        }
        const float *w = b->scene->world[p->point[i]];
        v[i] = (ChicagoRooftopT3dVertex){w[0], w[1], w[2], 0, 0};
        x += w[0];
        z += w[2];
        if (kind == 1) {
            v[i].s = p->uv[i][0];
            v[i].t = p->uv[i][1];
            if (v[i].s < 0 || v[i].s > 63 || v[i].t < 0 || v[i].t > 63) {
                return false;
            }
        } else if (kind == 2) {
            v[i].s = p->shade[i] + 16.f;
            if (v[i].s < 0 || v[i].s > 127) {
                return false;
            }
        }
    }
    const unsigned side = root == 2 ? 0 : fabsf(x) > fabsf(z) ? (x > 0 ? 1 : 3) : (z > 0 ? 2 : 0);
    if (kind != 1) {
        const unsigned row = kind == 0 ? 5 + material : material == 20 ? 4 : material - 3;
        for (unsigned i = 0; i < 4; ++i) {
            v[i].t = row + .5f;
        }
        return chicago_rooftop_mesh_write(
            b, chicago_rooftop_batch_key(2, 0, side, repeat, root != 0), primitive, group, v);
    }
    /* A 64x64 RGBA16 texture needs two 4 KiB uploads. Split each
     * face at the boundary in texture space and retain its painter rank. */
    for (unsigned strip = 0; strip < 2; ++strip) {
        ChicagoRooftopT3dVertex out[6], previous = v[3];
        unsigned n = 0;
        bool old = strip ? previous.t >= 32 : previous.t <= 32;
        for (unsigned i = 0; i < 4; ++i) {
            const ChicagoRooftopT3dVertex w = v[i];
            const bool inside = strip ? w.t >= 32 : w.t <= 32;
            if (inside != old) {
                const float f = (32.f - previous.t) / (w.t - previous.t);
                out[n++] = (ChicagoRooftopT3dVertex){
                    previous.x + (w.x - previous.x) * f, previous.y + (w.y - previous.y) * f,
                    previous.z + (w.z - previous.z) * f, previous.s + (w.s - previous.s) * f, 32.f};
            }
            if (inside) {
                out[n++] = w;
            }
            previous = w;
            old = inside;
        }
        if (n == 0) {
            continue;
        }
        if (n != 4) {
            return false;
        }
        if (strip) {
            for (unsigned i = 0; i < 4; ++i) {
                out[i].t -= 32.f;
            }
        }
        if (!chicago_rooftop_mesh_write(
                b, chicago_rooftop_batch_key(kind, material * 2 + strip, side, repeat, root != 0),
                primitive, group, out)) {
            return false;
        }
    }
    return true;
}

static bool chicago_rooftop_mesh_node(ChicagoRooftopMeshBuilder *b, unsigned index, unsigned root) {
    const KiProjectedDrawAsset *graph = b->graph;
    const KiProjectedDrawNode *node = graph->node + index;
    if (node->kind == 0) {
        if (!b->write) {
            if (b->mesh->branch_count == 64) {
                return false;
            }
            b->mesh->branches[b->mesh->branch_count++] = index;
        }
        return chicago_rooftop_mesh_node(b, graph->link[node->first], root) &&
               chicago_rooftop_mesh_node(b, graph->link[node->first + 1], root);
    }
    if (node->kind != 1) {
        return false;
    }
    if (node->leaf_kind) {
        return root == 2 && node->leaf_kind == 1;
    }
    for (unsigned i = 0; i < node->count; ++i) {
        const KiProjectedDrawGroup *g = graph->group + graph->link[node->first + i];
        for (unsigned j = 0; j < g->count; ++j) {
            if (!chicago_rooftop_mesh_quad(b, graph->group_link[g->first + j], root, g)) {
                return false;
            }
        }
    }
    return true;
}

static bool chicago_rooftop_make_mesh(void *memory, const KiProjectedDrawAsset *graph,
                                      const KiProjectedScene7 *scene) {
    ChicagoRooftopT3dMesh *mesh = memory;
    mesh->count = mesh->solid_count = mesh->branch_count = 0;
    mesh->phase = ~0u;
    mesh->rank_ready = mesh->tiles_ready = false;
    ChicagoRooftopMeshBuilder builder = {.mesh = mesh, .graph = graph, .scene = scene};
    for (unsigned root = 0; root < 3; ++root) {
        if (!chicago_rooftop_mesh_node(&builder, graph->root[root], root)) {
            return false;
        }
    }
    for (unsigned i = 1; i < mesh->count; ++i) {
        const ChicagoRooftopT3dBatch entry = mesh->batches[i];
        unsigned j = i;
        while (j && entry.key < mesh->batches[j - 1].key) {
            mesh->batches[j] = mesh->batches[j - 1];
            --j;
        }
        mesh->batches[j] = entry;
    }
    unsigned quads = 0;
    for (unsigned i = 0; i < mesh->count; ++i) {
        ChicagoRooftopT3dBatch *b = mesh->batches + i;
        b->first = quads;
        quads += b->count;
        for (unsigned k = 0; k < 3; ++k) {
            b->center[k] = 100;
            b->extent[k] = -100;
        }
    }
    if (!quads || quads > CHICAGO_ROOFTOP_T3D_QUADS) {
        return false;
    }
    mesh->quad_count = quads;
    builder.write = true;
    for (unsigned root = 0; root < 3; ++root) {
        if (!chicago_rooftop_mesh_node(&builder, graph->root[root], root)) {
            return false;
        }
    }
    for (unsigned i = 0; i < mesh->count; ++i) {
        ChicagoRooftopT3dBatch *b = mesh->batches + i;
        if (builder.counts[i] != b->count) {
            return false;
        }
        for (unsigned k = 0; k < 3; ++k) {
            const float lo = b->center[k], hi = b->extent[k];
            b->center[k] = (lo + hi) * .5f;
            b->extent[k] = (hi - lo) * .5f + .002f;
        }
    }
    data_cache_hit_writeback(mesh, sizeof *mesh);
    return true;
}
