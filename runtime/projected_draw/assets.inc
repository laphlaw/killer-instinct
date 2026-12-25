#define BASE UINT32_C(0x88610000)
#define NONE UINT32_MAX

static int word(const KiProjectedAsset *a, uint32_t address, uint32_t *out) {
    if (address < BASE) {
        return 0;
    }
    size_t offset = address - BASE;
    if (offset > a->bytes || a->bytes - offset < 4) {
        return 0;
    }
    const uint8_t *p = a->bundle + offset;
    *out = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    return 1;
}

static int real(const KiProjectedAsset *a, uint32_t address, float *out) {
    uint32_t value;
    if (!word(a, address, &value)) {
        return 0;
    }
    memcpy(out, &value, 4);
    return isfinite(*out);
}

static int point(const KiProjectedAsset *a, uint32_t address, uint32_t *out) {
    uint32_t value;
    if (!word(a, address, &value)) {
        return 0;
    }
    if (value & UINT32_C(0x80000000)) {
        if (value < a->root[11] || (value - a->root[11]) % 12) {
            return 0;
        }
        value = (value - a->root[11]) / 12;
    }
    if (value >= a->point_count) {
        return 0;
    }
    *out = value;
    return 1;
}

static int primitive(KiProjectedDrawAsset *a, uint32_t address, uint32_t *out) {
    for (unsigned i = 0; i < a->primitive_count; ++i) {
        if (a->primitive[i].offset == address - BASE) {
            *out = i;
            return 1;
        }
    }
    if (a->primitive_count == KI_PROJECTED_DRAW_ITEMS) {
        return 0;
    }
    *out = a->primitive_count++;
    KiProjectedDrawPrimitive *p = &a->primitive[*out];
    p->offset = address - BASE;
    uint32_t palette;
    if (!word(a->source, address, &p->kind) || p->kind > 2 ||
        !word(a->source, address + 4, &palette)) {
        return 0;
    }
    p->palette = (int32_t)palette;
    if (p->kind == 0 && !word(a->source, address + 8, &p->gate)) {
        return 0;
    }
    if (p->kind == 1 && !word(a->source, address + 76, &p->stride)) {
        return 0;
    }
    unsigned start = p->kind == 0 ? 16 : 12;
    if (!word(a->source, address + start - 4, &p->flags)) {
        return 0;
    }
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t shade = 0;
        if (!point(a->source, address + start + i * 4, &p->point[i])) {
            return 0;
        }
        if (p->kind == 2 && !word(a->source, address + 44 + i * 4, &shade)) {
            return 0;
        }
        p->shade[i] = (int32_t)shade;
        p->edge[i] = NONE;
        if (p->kind == 1) {
            for (unsigned k = 0; k < 2; ++k) {
                uint32_t uv;
                if (!word(a->source, address + 44 + i * 8 + k * 4, &uv)) {
                    return 0;
                }
                p->uv[i][k] = (int32_t)uv;
            }
        }
    }
    /* Source17abc/17efc: undirected shared edges, first encounter orientation,
     * reference multiplicity and primitive order. No captured workspace boot. */
    for (unsigned i = 0; i < 4; ++i) {
        if (p->flags & (1u << (i * 4))) {
            uint32_t x = p->point[i], y = p->point[(i + 1) % 4], edge = NONE;
            for (unsigned j = 0; j < a->edge_count; ++j) {
                const KiProjectedDrawEdge *e = &a->edge[j];
                if ((e->point[0] == x && e->point[1] == y) ||
                    (e->point[0] == y && e->point[1] == x)) {
                    edge = j;
                    break;
                }
            }
            if (edge == NONE) {
                if (a->edge_count == KI_PROJECTED_DRAW_LINKS) {
                    return 0;
                }
                edge = a->edge_count++;
                a->edge[edge] = (KiProjectedDrawEdge){{x, y}, 0};
            }
            ++a->edge[edge].references;
            p->edge[i] = edge;
        }
    }
    return 1;
}

static int group(KiProjectedDrawAsset *a, uint32_t address, uint32_t *out) {
    if (a->group_count == KI_PROJECTED_DRAW_ITEMS) {
        return 0;
    }
    *out = a->group_count++;
    KiProjectedDrawGroup *g = &a->group[*out];
    uint32_t count;
    for (unsigned i = 0; i < 4; ++i) {
        if (!real(a->source, address + i * 4, &g->plane[i])) {
            return 0;
        }
    }
    if (!word(a->source, address + 16, &count)) {
        return 0;
    }
    g->two_sided = !!(count & UINT32_C(0x80000000));
    if (g->two_sided) {
        count = 0u - count;
    }
    if (!count || count > KI_PROJECTED_DRAW_LINKS - a->group_link_count) {
        return 0;
    }
    g->first = a->group_link_count;
    g->count = count;
    a->group_link_count += count;
    for (unsigned i = 0; i < count; ++i) {
        uint32_t address_primitive;
        if (!word(a->source, address + 20 + i * 4, &address_primitive) ||
            !primitive(a, address_primitive, &a->group_link[g->first + i])) {
            return 0;
        }
    }
    return 1;
}

static int node(KiProjectedDrawAsset *a, uint32_t address, unsigned depth, int as_leaf,
                uint32_t *out) {
    if (depth >= 128 || a->node_count == KI_PROJECTED_DRAW_ITEMS) {
        return 0;
    }
    for (unsigned i = 0; i < a->node_count; ++i) {
        if (a->node[i].offset == address - BASE) {
            return 0;
        }
    }
    *out = a->node_count++;
    KiProjectedDrawNode *n = &a->node[*out];
    n->offset = address - BASE;
    if (!word(a->source, address, &n->kind) || n->kind > 2) {
        return 0;
    }
    if (as_leaf) {
        n->kind = 1;
    }
    if (n->kind == 1) {
        if (!word(a->source, address + 4, &n->leaf_kind) || n->leaf_kind > 2) {
            return 0;
        }
        if (n->leaf_kind == 2) {
            return 1; /* Actor leaf requires host owner later. */
        }
        if (!point(a->source, address + 8, &n->anchor)) {
            return 0;
        }
        if (n->leaf_kind == 1) {
            return 1; /* Sprite leaf decoded; owner must be supplied later. */
        }
        if (!word(a->source, address + 12, &n->count)) {
            return 0;
        }
    } else if (n->kind == 2) {
        if (!word(a->source, address + 4, &n->count)) {
            return 0;
        }
    } else {
        n->count = 2;
        for (unsigned i = 0; i < 3; ++i) {
            if (a->source->root[12]) {
                if (!real(a->source, address + 4 + i * 4, &n->plane[i])) {
                    return 0;
                }
            } else {
                uint32_t value;
                if (!word(a->source, address + 4 + i * 4, &value)) {
                    return 0;
                }
                /* Source187d8..18800 converts integer BSP planes once. */
                n->plane[i] = (float)(int32_t)value;
                if (i == 2) {
                    n->plane[i] /= 250.0f;
                }
            }
        }
    }
    if (!n->count || n->count > KI_PROJECTED_DRAW_LINKS - a->link_count) {
        return 0;
    }
    n->first = a->link_count;
    a->link_count += n->count;
    for (unsigned i = 0; i < n->count; ++i) {
        uint32_t child;
        unsigned start = n->kind == 0 || n->kind == 1 ? 16 : 8;
        if (!word(a->source, address + start + i * 4, &child)) {
            return 0;
        }
        if (n->kind == 1) {
            if (!group(a, child, &a->link[n->first + i])) {
                return 0;
            }
        } else if (!node(a, child, depth + 1, n->kind == 2, &a->link[n->first + i])) {
            return 0;
        }
    }
    return 1;
}

int ki_projected_draw_asset_open(KiProjectedDrawAsset *a, const KiProjectedAsset *source) {
    if (!a || !source ||
        (source->original_stage < KI1_STAGE_CASTLE_ROOFTOP ||
         source->original_stage > KI1_STAGE_SKY_PLATFORM) ||
        !source->bundle || source->back_count != 4) {
        return 0;
    }
    memset(a, 0, sizeof *a);
    a->source = source;
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t address;
        if (!word(source, source->root[1] + i * 4, &address) ||
            !node(a, address, 0, 0, &a->root[i])) {
            return 0;
        }
    }
    return 1;
}

int ki_projected_draw_static_actor_tail9(const KiProjectedDrawAsset *a) {
    if (!a || !a->source || a->source->original_stage != KI1_STAGE_SKY_PLATFORM ||
        a->source->point_count != 73 || a->source->front_count || a->source->root[14]) {
        return 0;
    }
    uint32_t objects, animated;
    if (!word(a->source, a->source->root[13], &animated) || animated ||
        !word(a->source, a->source->root[16], &objects) || objects) {
        return 0;
    }
    unsigned tail = a->root[3];
    if (a->node[tail].kind != 1 || a->node[tail].leaf_kind != 2) {
        return 0;
    }
    for (unsigned i = 0; i < a->node_count; ++i) {
        const KiProjectedDrawNode *n = &a->node[i];
        if (n->kind == 1 && n->leaf_kind && i != tail) {
            return 0;
        }
        if (n->kind != 2) {
            continue;
        }
        unsigned anchor = a->node[a->link[n->first]].anchor;
        for (unsigned j = 0; j < n->count; ++j) {
            const KiProjectedDrawNode *child = &a->node[a->link[n->first + j]];
            if (child->kind != 1 || child->leaf_kind || child->anchor != anchor) {
                return 0;
            }
        }
    }
    return 1;
}

int ki_projected_draw_actor_tail8(const KiProjectedDrawAsset *a) {
    if (!a || !a->source || a->source->original_stage != KI1_STAGE_DESERT_ROOFTOP ||
        a->source->point_count != 435 || a->source->front_count || a->source->root[14] != 2) {
        return 0;
    }
    const KiProjectedDrawNode *array = &a->node[a->root[0]];
    static const unsigned anchor[8] = {32, 65, 98, 131, 329, 364, 399, 434};
    if (array->kind != 2 || array->count != 8) {
        return 0;
    }
    for (unsigned j = 0; j < 8; ++j) {
        const KiProjectedDrawNode *n = &a->node[a->link[array->first + j]];
        if (n->kind != 1 || n->leaf_kind || n->anchor != anchor[j]) {
            return 0;
        }
    }
    for (unsigned root = 1; root < 4; ++root) {
        const KiProjectedDrawNode *n = &a->node[a->root[root]];
        if (n->kind != 1 || n->leaf_kind != (root == 3 ? 2u : 0u)) {
            return 0;
        }
    }
    /* No additional sorted arrays or sprite owners may be silently omitted. */
    for (unsigned i = 0; i < a->node_count; ++i) {
        const KiProjectedDrawNode *n = &a->node[i];
        if (n->kind == 0 || (n->kind == 2 && i != a->root[0]) ||
            (n->kind == 1 && n->leaf_kind && i != a->root[3])) {
            return 0;
        }
    }
    return 1;
}

int ki_projected_draw_actor_tail7(const KiProjectedDrawAsset *a) {
    if (!a || !a->source || a->source->original_stage != KI1_STAGE_CHICAGO_ROOFTOP ||
        a->source->point_count != 455 || a->source->front_count || a->source->root[14]) {
        return 0;
    }
    unsigned sprites = 0, tail = a->root[3];
    if (a->node[tail].kind != 1 || a->node[tail].leaf_kind != 2) {
        return 0;
    }
    for (unsigned i = 0; i < a->node_count; ++i) {
        const KiProjectedDrawNode *n = &a->node[i];
        if (n->kind == 2) {
            return 0;
        }
        if (n->kind != 1) {
            continue;
        }
        if (n->leaf_kind == 2 && i != tail) {
            return 0;
        }
        if (n->leaf_kind == 1) {
            ++sprites;
        }
    }
    return sprites == 4;
}

int ki_projected_draw_mixed_actor6(const KiProjectedDrawAsset *a) {
    if (!a || !a->source || a->source->original_stage != KI1_STAGE_CASTLE_ROOFTOP ||
        a->source->point_count != 446 || a->source->front_count || a->source->root[14] != 1) {
        return 0;
    }
    const KiProjectedDrawNode *n = &a->node[a->root[3]];
    static const unsigned kinds[9] = {0, 1, 0, 1, 0, 1, 0, 1, 2};
    static const unsigned anchors[8] = {216, 442, 218, 443, 344, 444, 342, 445};
    if (n->kind != 2 || n->count != 9) {
        return 0;
    }
    unsigned sprites = 0, actors = 0;
    for (unsigned j = 0; j < 9; ++j) {
        const KiProjectedDrawNode *c = &a->node[a->link[n->first + j]];
        if (c->kind != 1 || c->leaf_kind != kinds[j] || (j < 8 && c->anchor != anchors[j])) {
            return 0;
        }
    }
    for (unsigned i = 0; i < a->node_count; ++i) {
        const KiProjectedDrawNode *c = &a->node[i];
        if (c->kind == 2 && i != a->root[3]) {
            return 0;
        }
        if (c->kind == 1) {
            sprites += c->leaf_kind == 1;
            actors += c->leaf_kind == 2;
        }
    }
    return sprites == 4 && actors == 1;
}

void ki_projected_draw_state_init(KiProjectedDrawState *s, const KiProjectedDrawAsset *a) {
    memset(s, 0, sizeof *s);
    memcpy(s->order, a->link, a->link_count * sizeof *a->link);
}

void ki_projected_draw_begin(KiProjectedDrawState *s, const KiProjectedDrawAsset *a) {
    memset(s->visits, 0, a->edge_count * sizeof *s->visits);
    memset(s->filled, 0, a->edge_count * sizeof *s->filled);
}

int ki_projected_materials_open(KiProjectedMaterials *m, const KiProjectedAsset *a) {
    if (!m || !a || !a->bundle || a->original_stage < KI1_STAGE_CASTLE_ROOFTOP ||
        a->original_stage > KI1_STAGE_DESERT_ROOFTOP) {
        return 0;
    }
    memset(m, 0, sizeof *m);
    /* Original runtime6 binding880359f0=8861a184; source15ee8 has8tables.
     * Read LOD0 only. Derived bank addresses can exceed the disk bundle. */
    for (unsigned i = 0; i < 8; ++i) {
        uint32_t address, header;
        if (!word(a, BASE + 0xa184 + i * 4, &address) || !word(a, address, &header) ||
            header != 0x00400040u || address < BASE || (size_t)(address - BASE) > a->bytes ||
            a->bytes - (address - BASE) < 8200) {
            return 0;
        }
        const uint8_t *p = a->bundle + (address - BASE) + 8;
        for (unsigned j = 0; j < 4096; ++j) {
            m->texture[0][i][j] = (uint16_t)((unsigned)p[j * 2] | (unsigned)p[j * 2 + 1] << 8);
        }
        if (!ki_projected_texture_filter64(m->texture[1][i], m->texture[0][i], 4096)) {
            return 0;
        }
    }
    m->source = a;
    return 1;
}

int ki_projected_palette20(uint16_t colors[32], unsigned phase) {
    if (!colors || phase >= 128 || (phase & 1)) {
        return 0;
    }
    static const uint16_t pulse[8] = {31, 28, 24, 20, 16, 12, 8, 4};
    for (unsigned i = 0; i < 32; ++i) {
        unsigned index = ((phase >> 1) + i) & 63;
        colors[i] = index < 8 ? pulse[index] : 0;
    }
    return 1;
}
