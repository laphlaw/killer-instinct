static int draw_sort(const KiProjectedDrawAsset *a, KiProjectedDrawState *s,
                     const KiProjectedScene *scene, unsigned index, const int32_t *actor_scale) {
    if (!a || !s || !scene || !a->source || index >= a->node_count ||
        scene->point_count != a->source->point_count) {
        return 0;
    }
    const KiProjectedDrawNode *n = &a->node[index];
    if (n->kind != 2) {
        return 0;
    }
    uint32_t *order = s->order + n->first;
    for (unsigned i = 0; i < n->count; ++i) {
        if (order[i] >= a->node_count) {
            return 0;
        }
        const KiProjectedDrawNode *child = &a->node[order[i]];
        if (child->kind != 1 || child->leaf_kind > 2) {
            return 0;
        }
        if (child->leaf_kind == 2) {
            if (!actor_scale) {
                return 0;
            }
        } else if (child->anchor >= scene->point_count) {
            return 0;
        }
    }
    int swapped;
    do {
        swapped = 0;
        for (unsigned i = 1; i < n->count; ++i) {
            const KiProjectedDrawNode *x = &a->node[order[i - 1]], *y = &a->node[order[i]];
            int32_t x_scale = x->leaf_kind == 2 ? *actor_scale : scene->projected[x->anchor][2];
            int32_t y_scale = y->leaf_kind == 2 ? *actor_scale : scene->projected[y->anchor][2];
            if (y_scale < x_scale) {
                uint32_t t = order[i - 1];
                order[i - 1] = order[i];
                order[i] = t;
                swapped = 1;
            }
        }
    } while (swapped);
    return 1;
}

int ki_projected_draw_sort(const KiProjectedDrawAsset *a, KiProjectedDrawState *s,
                           const KiProjectedScene *scene, unsigned index) {
    return draw_sort(a, s, scene, index, NULL);
}

int ki_projected_draw_sort6(const KiProjectedDrawAsset *a, KiProjectedDrawState *s,
                            const KiProjectedScene *scene, unsigned index, int32_t actor_scale) {
    if (!a || !a->source || a->source->original_stage != KI1_STAGE_CASTLE_ROOFTOP) {
        return 0;
    }
    return draw_sort(a, s, scene, index, &actor_scale);
}
