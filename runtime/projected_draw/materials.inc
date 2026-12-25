int ki_projected_material_fill(uint16_t pixels[76800], const KiProjectedDrawAsset *a,
                               const KiProjectedScene *scene, const KiProjectedDrawView *view,
                               const KiProjectedMaterials *m, unsigned index,
                               KiProjectedDrawStats *stats) {
    if (!pixels || !a || !a->source || !scene || !view || !stats || index >= a->primitive_count ||
        scene->point_count != a->source->point_count) {
        return 0;
    }
    const KiProjectedDrawPrimitive *p = &a->primitive[index];
    if (p->kind == 0 && p->gate) {
        return 1; /* Source14e4c bypasses fill AND edges. */
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (!scene->projected[p->point[i]][2]) {
            return 1;
        }
    }
    int32_t solid = p->palette;
    if (p->kind == 0 && solid == 0x18c6) {
        /* Source14e20..14e38 substitutes signed palette0[32]. Only variant6
         * contains the sentinel; unsupported negative/blended fills still reject. */
        unsigned stride = view->palette_stride ? view->palette_stride : 16;
        if (a->source->original_stage != KI1_STAGE_CASTLE_ROOFTOP || !view->palette ||
            !view->palette_count || stride <= 32 || !view->palette_sizes ||
            view->palette_sizes[0] <= 32 || view->palette_sizes[0] > stride) {
            return 0;
        }
        solid = (int16_t)((const uint16_t *)view->palette)[32];
    }
    if (p->kind == 0 && (solid < 0 || solid > 65535)) {
        return 0;
    }
    if (p->kind == 2 &&
        (p->palette < 0 || (unsigned)p->palette >= view->palette_count || !view->palette)) {
        return 0;
    }
    if (p->kind == 2 && view->clip_mode && p->palette != 5) {
        return 1;
    }
    if (p->kind == 1 &&
        (!m || m->source != a->source || p->palette < 0 || p->palette >= 8 || p->stride != 7)) {
        return 0;
    }
    if (p->kind > 2) {
        return 0;
    }
    unsigned palette_stride = view->palette_stride ? view->palette_stride : 16;
    unsigned palette_colors =
        p->kind == 2 && view->palette_sizes ? view->palette_sizes[p->palette] : 16;
    if (p->kind == 2 && (!palette_colors || palette_colors > palette_stride)) {
        return 0;
    }
    uint16_t guarded[84];
    const uint16_t *shades = NULL;
    int first = 0;
    if (p->kind == 2) {
        shades = (const uint16_t *)view->palette + (size_t)p->palette * palette_stride;
        if ((a->source->original_stage >= KI1_STAGE_CASTLE_ROOFTOP &&
             a->source->original_stage <= KI1_STAGE_SKY_PLATFORM) &&
            p->palette < 10 && view->palette7) {
            /* Original ordinary slots0..9 on every projected stage. Thin triangles may read
             * beyond constructor guards into the retained graphics bank. */
            shades = view->palette7->colors;
            palette_colors = KI_PROJECTED_PALETTE7_WORDS;
            first = -(KI_PROJECTED_PALETTE7_PREFIX_WORDS + 128 * p->palette);
        } else if (a->source->original_stage == KI1_STAGE_CHICAGO_ROOFTOP && p->palette == 20 &&
                   view->palette7) {
            if (view->palette7_phase >= 128 || (view->palette7_phase & 1)) {
                return 0;
            }
            shades = view->palette7->pulse;
            palette_colors = 256;
            first = -(64 + (int)(view->palette7_phase >> 1));
        } else if (a->source->original_stage == KI1_STAGE_CASTLE_ROOFTOP ||
                   a->source->original_stage == KI1_STAGE_DESERT_ROOFTOP ||
                   a->source->original_stage == KI1_STAGE_SKY_PLATFORM ||
                   (a->source->original_stage == KI1_STAGE_CHICAGO_ROOFTOP && p->palette < 20)) {
            /* Source18f6c writes ten first/last-color words on BOTH sides.
             * Integer interpolation can cross zero even with valid vertices. */
            unsigned slot = a->source->original_stage == KI1_STAGE_CHICAGO_ROOFTOP
                                ? (unsigned)p->palette % 10
                                : (unsigned)p->palette;
            unsigned generated = slot == 0 || slot == 7 ? 64 : 15;
            if (palette_colors < generated) {
                return 0;
            }
            for (unsigned i = 0; i < 10; ++i) {
                guarded[i] = shades[0];
            }
            memcpy(guarded + 10, shades, generated * sizeof *shades);
            for (unsigned i = 0; i < 10; ++i) {
                guarded[10 + generated + i] = shades[generated - 1];
            }
            shades = guarded;
            palette_colors = generated + 20;
            first = -10;
        }
    }
    const unsigned order[2][3] = {{0, 1, 2}, {0, p->kind == 0 ? 2 : 3, p->kind == 0 ? 3 : 2}};
    int32_t scale[4];
    for (unsigned i = 0; i < 4; ++i) {
        scale[i] = scene->projected[p->point[i]][2];
    }
    for (unsigned t = 0; t < 2; ++t) {
        if (p->kind == 1) {
            KiTexturedVertex v[3];
            for (unsigned j = 0; j < 3; ++j) {
                unsigned i = order[t][j];
                const int32_t *q = scene->projected[p->point[i]];
                v[j] = (KiTexturedVertex){q[0] >> 16, q[1] >> 16, p->uv[i][0], p->uv[i][1]};
            }
            unsigned bank = !!ki_projected_texture_lod(scale);
            if (!ki_hardware_textured_triangle(pixels, bank, p->palette, v)) {
                ki_hardware_flush();
                const uint16_t *texture = ki_hardware_fallback_texture(
                    pixels, m->texture[bank][p->palette], bank, p->palette);
                if (!ki_projected_texture64_triangle(pixels, texture, 4096, v[0], v[1], v[2],
                                                     &stats->triangle_writes)) {
                    return 0;
                }
            }
        } else {
            KiShadedVertex v[3];
            for (unsigned j = 0; j < 3; ++j) {
                unsigned i = order[t][j];
                const int32_t *q = scene->projected[p->point[i]];
                v[j] = (KiShadedVertex){q[0] >> 16, q[1] >> 16, p->shade[i]};
            }
            if (p->kind == 0) {
                if (!ki_hardware_solid_triangle(pixels, (uint16_t)solid, v)) {
                    ki_hardware_flush();
                    uint16_t color = ki_hardware_fallback_color(pixels, (uint16_t)solid);
                    if (!ki_projected_solid_triangle(pixels, color, v[0], v[1], v[2],
                                                     &stats->triangle_writes)) {
                        return 0;
                    }
                }
            } else if (!ki_hardware_shaded_triangle(pixels, shades, palette_colors, first,
                                                    p->palette, v)) {
                ki_hardware_flush();
                const uint16_t *fallback =
                    ki_hardware_fallback_palette(pixels, shades, palette_colors);
                if (!ki_projected_shaded_triangle_range(pixels, fallback, palette_colors, first,
                                                        v[0], v[1], v[2],
                                                        &stats->triangle_writes)) {
                    return 0;
                }
            }
        }
        ++stats->triangles;
    }
    return 1;
}

/* Source14b64 stable ascending signed projected-scale bubble sort.
 * Order persists across frames: equal keys retain their previous order. */
