/* Projectiles, resources and the end of the fighter pass. Private section of raw_fighters.c. */

#include "frost.inc"

bool ki_n64_sabrewulf_bats = true;

__attribute__((optimize("Os"))) void ki_fighters_draw_projectile(KiSurface *frame,
                                                                 const KiEffect *e) {
    surface_bgr = KI_SURFACE_BGR(frame);
    const bool native_projectile = !surface_bgr && !ki_feedback_region_mode && e->type == 18;
    const bool exact_flat_projectile = flat_fight_stage && native_projectile;
    const bool shockwave = native_projectile && e->character == KI_CHARACTER_GLACIUS &&
                           e->group == 99 && e->glow == 99 &&
                           (!visual_finishing || !visual_finishing->scene.phase);
    if (!e->frame || (e->type == 22 && !ki_n64_glacius_frost)) {
        return;
    }
    if (e->character == KI_CHARACTER_SABREWULF && e->type == 18 && e->kind == 20 &&
        !ki_n64_sabrewulf_bats) {
        return;
    }
    unsigned p = e->character;
    assert(p < KI_FIGHTER_ASSET_CHARACTERS && e->owner < 2);
    uint16_t *pixels = ki_cpu_address(frame->buffer);
    KiHitEffectVisual v = {e->sx,
                           e->sy,
                           e->stretch_x ? (e->scale * e->stretch_x) >> 12 : e->scale,
                           e->stretch_y ? (e->scale * e->stretch_y) >> 12 : e->scale,
                           e->facing,
                           1};
    const bool pose_copy = e->type == 30;
    const unsigned glow_phase = pose_copy ? e->glow_phase : 0;
    if (KI_RENDER_FX_ALLOW(KI_RENDER_FX_PROJECTILE_GLOW) && e->glow < 200 && e->glow &&
        e->glow != 96 && (!pose_copy || !(e->render_flags & 4)) && glow_phase != 0x5f &&
        glow_allow(e)) {
        uint64_t extra_start = KI_RENDER_FX_BEGIN(KI_RENDER_FX_PROJECTILE_GLOW, p);
        assert(e->color < 14);
        const KiFighterGroup *g = ki_fighter_glow_group(p, e->glow);
        unsigned cinematic = ki_fighter_effect_cinematic(visual_finishing, e, e->glow);
        if (cinematic && ki_cinematics[p][cinematic - 1].glow.frames) {
            g = &ki_cinematics[p][cinematic - 1].glow;
        }
        const uint8_t *raw = load_effect_frame(g, e->frame);
        uint16_t faded[32];
        const uint16_t *palette =
            ki_fighter_glow_gradient(effect_palettes[e->color], glow_phase, faded);
        const int right = pose_copy ? e->body_clip >> 16 : 0;
        if ((exact_flat_projectile || shockwave) && !right) {
            /* Glacius's dense glow packets fit the declared width. Reuse
             * clipped column edges for every row of the same pose. */
            if (p != KI_CHARACTER_GLACIUS || e->glow != 99 ||
                !ki_n64_additive_rect_mapped(pixels, &v, raw, palette, 0, 320)) {
                ki_n64_flat_additive_rect_draw(pixels, &v, raw, palette, 0, 320, 240);
            }
        } else {
            ki_hit_effect_draw_bounds_raw(pixels, &v, raw, palette, 0, right ? right : 320);
        }
        KI_RENDER_FX_END(KI_RENDER_FX_PROJECTILE_GLOW, p, extra_start);
    }
    /* Original actor95 bit0 omits the body; additive glow is independent. */
    if (e->render_flags & 1) {
        return;
    }
    uint64_t body_start = KI_RENDER_FX_BEGIN(KI_RENDER_FX_PROJECTILE_BODY, p);
    unsigned cinematic = ki_fighter_effect_cinematic(visual_finishing, e, e->group);
    const KiFighterGroup *g =
        cinematic
            ? &ki_cinematics[p][cinematic - 1].body
            : ki_fighter_body_group(p, e->group); /* A type 31 actor carries one frozen body pose.
                                                   * Read the frame through the same validated
                                                   * stream path as the live fighter. */
    /* The existing per-frame loader shares the same group cache owner and
     * falls back to a complete read when its header cannot be sliced. */
    /* These original additive launch groups can use the per-pose reader and
     * the mapped painter on any native RGBA fight surface. */
    const bool bounded_launch = (p == KI_CHARACTER_ORCHID && e->group == 83) ||
                                (p == KI_CHARACTER_RIPTOR && e->group == 73);
    const bool mapped_launch = bounded_launch && !cinematic && native_projectile && e->glow == 96;
    /* A fully paged bank would decompress the entire cinematic group for one actor pose. */
    const bool paged_cinematic = cinematic && !body_bank.raw_prefix;
    /* These copied poses share slots with the fighters. Avoid decoding a
     * whole animation on first use or after a slot eviction. */
    const bool stream_pose =
        pose_copy && ((p == KI_CHARACTER_CINDER && e->group == 151) || /* Lava Pool */
                      (p == KI_CHARACTER_SPINAL && e->group == 104) || /* Skeleton Grab */
                      (p == KI_CHARACTER_RIPTOR && e->group == 157) || /* Tail Stab */
                      (p == KI_CHARACTER_JAGO && e->group == 101));    /* Sword Stab */
    KiN64CinematicPose slice = {0};
    /* Compact tables may alias identical ordinary poses. Match the original
     * actor and group explicitly for the two special cache paths. */
    const uint8_t *pose = e->type == 22 && !cinematic && p == KI_CHARACTER_GLACIUS && e->group == 2
                              ? frost_frame(g, e->frame)
                              : NULL;
    /* Sabrewulf's orbiting and flying bats share a small body animation.
     * Keep it in one effect line so it can't evict the fighter's trailing pose. */
    if (e->type == 18 && !cinematic && p == KI_CHARACTER_SABREWULF && e->group == 150 &&
        g->bytes <= KI_EFFECT_FRAME_BYTES) {
        pose = cached_effect_frame(g, e->frame, KI_EFFECT_FRAME_BYTES, read_body_effect);
    }
    if (!pose) {
        slice = load_body_pose(e->owner, g, e->frame,
                               paged_cinematic || stream_pose || e->type == 31 ||
                                   exact_flat_projectile || mapped_launch || shockwave,
                               true);
        pose = slice.pixels;
    }
    v.additive = 0;
    /* 01c78 retains sentinel96 in s6 and skips the separate glow lookup.
     * 107a8 then selects1180c for the body itself, using actor8E palette. */
    if (e->glow == 96) {
        ki_assert(g->additive_rle && e->color < 14, "Additive projectile body unavailable");
        v.additive = 1;
        const uint16_t *palette = effect_palettes[e->color];
        uint16_t faded[32];
        if (e->type == 18 && e->kind == 11 && e->flame_fade) {
            unsigned shift = (e->flame_fade & 0x3e) >> 1;
            for (unsigned i = 0; i < 32; ++i) {
                faded[i] = i < shift ? 0 : palette[i - shift];
            }
            palette = faded;
        }
        int left = e->body_clip & 65535, right = e->body_clip >> 16 ? e->body_clip >> 16 : 320;
        /* Glacius's ambient frost uses bounded additive rows in both facings. */
        if (e->type == 22 && ki_n64_additive_rect_mapped(pixels, &v, pose, palette, left, right)) {
            KI_RENDER_FX_END(KI_RENDER_FX_PROJECTILE_BODY, p, body_start);
            return;
        }
        if (exact_flat_projectile) {
            const bool inside = e->character == KI_CHARACTER_THUNDER && e->group == 62 &&
                                ki_n64_additive_rect_inside(pixels, &v, pose, palette, left, right);
            const bool dense = (e->character == KI_CHARACTER_ORCHID && e->group == 83) ||
                               (e->character == KI_CHARACTER_JAGO && e->group == 88);
            if (!inside &&
                !(dense && ki_n64_additive_rect_mapped(pixels, &v, pose, palette, left, right))) {
                ki_n64_flat_additive_rect_draw(pixels, &v, pose, palette, left, right, 240);
            }
        } else if (!mapped_launch ||
                   !ki_n64_additive_rect_mapped(pixels, &v, pose, palette, left, right)) {
            ki_hit_effect_draw_bounds_raw(pixels, &v, pose, palette, left, right);
        }
        KI_RENDER_FX_END(KI_RENDER_FX_PROJECTILE_BODY, p, body_start);
        return;
    }
    ki_assert(g->body_rle, "Projectile body group unavailable");
    uint16_t override[128];
    const uint16_t *colors = (player_palette_active[e->owner] && visual_character[e->owner] == p)
                                 ? player_colors[e->owner]
                                 : palette_bgr[p];
    if ((e->type == 18 || e->type == 19 || e->type == 31) && e->palette) {
        ki_assert(source_palettes && e->palette <= source_palette_count,
                  "Projectile original body palette unavailable");
        const uint8_t *original = source_palettes + (e->palette - 1) * 256;
        /* The shadow ramp below replaces the first 120 source colors. */
        for (unsigned i = e->type == 31 ? 120 : 0; i < 128; ++i) {
            override[i] = ki_fx_le16(original + i * 2);
        }
        colors = override;
    }
    if (e->type == 31) {
        /* 01b90: palette67 gray ramp plus the source body's last eight colors.
         * This is an opaque silhouette, not additive blending or age fading. */
        for (unsigned i = 0; i < 120; ++i) {
            override[i] = (i >> 2) * 0x421;
        }
        if (colors != override) {
            memcpy(override + 120, colors + 120, 8 * sizeof(*colors));
        }
        colors = override;
    }
    if (p == KI_CHARACTER_GLACIUS && e->type == 18 && e->glow == 99) {
        ++glow_body;
    }
    int left = e->body_clip & 65535, right = e->body_clip >> 16 ? e->body_clip >> 16 : 320;
    /* Axe Uppercut projects a type 32 body through the camera. The span
     * painter clips invisible rows before expanding the scaled runs. */
    if (e->type == 31 || (e->type == 32 && v.scale_x > 4096 && v.scale_y > 0)) {
        draw_shadow_spans(pixels, &v, pose, colors, left, right, 240);
    } else if (shockwave) {
        KiScaledSpriteFrame shape = 0;
        if (!ki_draw_scaled_sprite_interior(pixels, &v, pose, slice.bytes, colors, left, right, 240,
                                            &shape)) {
            ki_hit_effect_draw_bounds_raw(pixels, &v, pose, colors, left, right);
        }
    } else {
        ki_hit_effect_draw_bounds_raw(pixels, &v, pose, colors, left, right);
    }
    KI_RENDER_FX_END(KI_RENDER_FX_PROJECTILE_BODY, p, body_start);
}

void ki_fighters_draw_end(KiSurface *frame) {
    if (ki_n64_coliseum_retire_body_borrows) {
        ki_n64_coliseum_retire_body_borrows();
    }
    ki_cpu_write_end(ki_cpu_address(frame->buffer), 320 * 240 * 2);
    ++palette_counts.frames;
    if (palette_counts.frames == 1 || palette_counts.frames % 120 == 0) {
        debugf("FIGHTER_PALETTE_CACHE frames=%u rebuilds=%u selected_rebuilds=%u "
               "selected_cached=%u selected_raw=%u invalid=%u anchor=%u\n",
               palette_counts.frames, palette_counts.rebuilds, palette_counts.selected_rebuilds,
               palette_counts.selected_cached, palette_counts.selected_raw, palette_counts.invalid,
               palette_counts.anchor);
    }
}

void ki_fighters_draw_resource(KiSurface *frame, const KiParticle *p, const int32_t point[3]) {
    surface_bgr = KI_SURFACE_BGR(frame);
    /* 02538/025b4: group150, phase/4 and original body palette13 or37.
     * A just-created skull is not projected/drawn until its next update. */
    if (!(p->color & 128) || !KI_RENDER_FX_ALLOW(KI_RENDER_FX_RESOURCE)) {
        return;
    }
    uint64_t extra_start = KI_RENDER_FX_BEGIN(KI_RENDER_FX_RESOURCE, p->resource_owner);
    unsigned palette = p->color & 127;
    ki_assert(palette == 13 || palette == 37, "Resource palette unavailable");
    const KiFighterGroup *g = ki_fighter_body_group(KI_CHARACTER_SPINAL, 150);
    const uint8_t *raw = load_group(p->resource_owner, g);
    unsigned slot = (p->phase >> 2) + 1;
    KiHitEffectVisual v = {point[0], point[1], point[2] >> 9, point[2] >> 9, 1, 0};
    ki_hit_effect_draw_raw(ki_cpu_address(frame->buffer), &v,
                           raw + frame_offset(raw, slot, g->frames),
                           palette_bgr[palette == 13 ? KI_CHARACTER_SPINAL : KI_CHARACTER_CINDER]);
    KI_RENDER_FX_END(KI_RENDER_FX_RESOURCE, p->resource_owner, extra_start);
}

void ki_fighters_draw(KiSurface *frame, const KiSimulation *sim) {
    ki_fighters_draw_begin(frame, sim);
    for (int p = 1; p >= 0; --p) {
        ki_fighters_draw_player(frame, sim, p);
    }
    ki_fighters_draw_end(frame);
}
