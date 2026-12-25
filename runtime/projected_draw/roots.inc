int ki_projected_draw_root(uint16_t pixels[76800], const KiProjectedDrawAsset *a,
                           KiProjectedDrawState *s, const KiProjectedScene *scene,
                           const KiProjectedDrawView *v, unsigned root,
                           KiProjectedDrawStats *stats) {
    if (!pixels || !a || !s || !scene || !v || !stats || root >= 4 || !a->source ||
        scene->point_count != a->source->point_count) {
        return 0;
    }
    return draw_node(
        &(Draw){
            .pixels = pixels, .asset = a, .state = s, .scene = scene, .view = v, .stats = stats},
        a->root[root], 0);
}

int ki_projected_draw_root_materials(uint16_t pixels[76800], const KiProjectedDrawAsset *a,
                                     KiProjectedDrawState *s, const KiProjectedScene *scene,
                                     const KiProjectedDrawView *v, const KiProjectedMaterials *m,
                                     unsigned root, KiProjectedDrawStats *stats) {
    if (!pixels || !a || !s || !scene || !v || !stats || !m || m->source != a->source ||
        root >= 4 || !a->source || scene->point_count != a->source->point_count) {
        return 0;
    }
    return draw_node(&(Draw){.pixels = pixels,
                             .asset = a,
                             .state = s,
                             .scene = scene,
                             .view = v,
                             .stats = stats,
                             .materials = m},
                     a->root[root], 0);
}

int ki_projected_draw_root7(uint16_t pixels[76800], const KiProjectedDrawAsset *a,
                            KiProjectedDrawState *s, const KiProjectedScene *scene,
                            const KiProjectedDrawView *v, const KiProjectedMaterials *m,
                            const KiProjectedSpriteAsset sprites[4], unsigned root,
                            KiProjectedDrawStats *stats) {
    if (!pixels || !a || !s || !scene || !v || !stats || !m || !sprites || root >= 3 ||
        !ki_projected_draw_actor_tail7(a) || m->source != a->source ||
        scene->point_count != a->source->point_count) {
        return 0;
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (sprites[i].source != a->source) {
            return 0;
        }
        unsigned matches = 0;
        for (unsigned n = 0; n < a->node_count; ++n) {
            if (a->node[n].kind == 1 && a->node[n].leaf_kind == 1 &&
                a->node[n].anchor == sprites[i].point) {
                ++matches;
            }
        }
        if (matches != 1) {
            return 0;
        }
        for (unsigned j = 0; j < i; ++j) {
            if (sprites[j].point == sprites[i].point) {
                return 0;
            }
        }
    }
    return draw_node(&(Draw){.pixels = pixels,
                             .asset = a,
                             .state = s,
                             .scene = scene,
                             .view = v,
                             .stats = stats,
                             .materials = m,
                             .sprites = sprites},
                     a->root[root], 0);
}

int ki_projected_draw_fall7(uint16_t pixels[76800], const KiProjectedDrawAsset *a,
                            KiProjectedDrawState *s, const KiProjectedScene *initial,
                            const KiProjectedMotion *motion, const KiProjectedDrawView *view,
                            const KiProjectedMaterials *materials,
                            const KiProjectedSpriteAsset sprites[4], KiProjectedDrawStats *stats) {
    if (!initial || !motion || !view || !a || !a->source ||
        a->source->original_stage != KI1_STAGE_CHICAGO_ROOFTOP ||
        initial->point_count != KI_CHICAGO_ROOFTOP_POINTS) {
        return 0;
    }
    KiProjectedScene scene = *initial;
    KiProjectedMotion camera = *motion;
    KiProjectedDrawView v = *view;
    v.clip_mode = 1;
    for (int i = 0; i < ki_projected_fall_parameters(7)->background_repeats; ++i) {
        ki_projected_scene7_fall_step(&camera, scene.world, scene.projected);
        memcpy(v.origin, camera.origin, sizeof v.origin);
        if (!ki_projected_draw_root7(pixels, a, s, &scene, &v, materials, sprites, 1, stats)) {
            return 0;
        }
    }
    return 1;
}

int ki_projected_draw_root6(uint16_t pixels[76800], const KiProjectedDrawAsset *a,
                            KiProjectedDrawState *s, const KiProjectedScene *scene,
                            const KiProjectedDrawView *v, const KiProjectedMaterials *m,
                            const KiProjectedSpriteAsset sprites[4], int32_t actor_scale,
                            KiProjectedActorDraw actor, void *context, unsigned root,
                            KiProjectedDrawStats *stats) {
    if (!pixels || !a || !s || !scene || !v || !stats || !m || !sprites || !actor || root >= 4 ||
        !ki_projected_draw_mixed_actor6(a) || m->source != a->source ||
        scene->point_count != a->source->point_count) {
        return 0;
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (sprites[i].source != a->source) {
            return 0;
        }
        unsigned matches = 0;
        for (unsigned n = 0; n < a->node_count; ++n) {
            if (a->node[n].kind == 1 && a->node[n].leaf_kind == 1 &&
                a->node[n].anchor == sprites[i].point) {
                ++matches;
            }
        }
        if (matches != 1) {
            return 0;
        }
        for (unsigned j = 0; j < i; ++j) {
            if (sprites[j].point == sprites[i].point) {
                return 0;
            }
        }
    }
    const KiProjectedDrawNode *n = &a->node[a->root[3]];
    /* Reject a corrupt/nonpermutation scene order before touching pixels. */
    unsigned seen = 0;
    for (unsigned i = 0; i < 9; ++i) {
        unsigned j = 0;
        while (j < 9 && s->order[n->first + i] != a->link[n->first + j]) {
            ++j;
        }
        if (j == 9 || (seen & (1u << j))) {
            return 0;
        }
        seen |= 1u << j;
    }
    return draw_node(&(Draw){.pixels = pixels,
                             .asset = a,
                             .state = s,
                             .scene = scene,
                             .view = v,
                             .stats = stats,
                             .materials = m,
                             .sprites = sprites,
                             .actor_scale = &actor_scale,
                             .actor = actor,
                             .actor_context = context},
                     a->root[root], 0);
}
