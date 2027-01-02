/* Decoding each player's current body frame. Private section of raw_fighters.c. */

static void prepare_frame(unsigned player, const KiFighter *fighter, bool sky_platform_unity,
                          unsigned allow_selected_cache) {
    unsigned group_id = visual_group[player];
    assert(group_id < 200);
    unsigned character = visual_character[player];
    assert(character < KI_FIGHTER_ASSET_CHARACTERS);
    const KiFighterGroup *group = visual_cinematic[player]
                                      ? &ki_cinematics[character][visual_cinematic[player] - 1].body
                                      : ki_fighter_body_group(character, group_id);
    ki_assert(group->body_rle, "Non-body effect group %u selected as a fighter", group_id);
    const KiN64CinematicPose view =
        load_body_pose(player, group, visual_frame[player], true, false);
    unsigned off = view.offset;
    KI_FINISHER_REPLAY_POSE(player, character, visual_cinematic[player], visual_frame[player],
                            view);
    FrameCache *f = &frames[player];
    bool selected = allow_selected_cache && player_palette_active[player];
    if (!f->raw || f->group_offset != group->offset || f->frame_offset != off) {
        f->scaled_frame = KI_SCALED_SPRITE_UNCHECKED;
    }
    f->shadow_bytes = view.bytes;
    f->draw_sky_platform_unity = false;
    if (sky_platform_unity && f->shadow_bytes >= 8) {
        const uint8_t *pose = view.pixels;
        int facing = fighter->facing;
        int x = (int)floorf(fighter->screen_x + 0.5f) - facing * (int16_t)ki_fx_le16(pose);
        int width = ki_fx_le16(pose + 4);
        int left = facing > 0 ? x : x - width + 1;
        int right = facing > 0 ? x + width - 1 : x;
        bool exact_selected_anchor = true;
        if (player_palette_active[player]) {
            int y = (int)floorf(fighter->screen_y + 0.5f) + (int16_t)ki_fx_le16(pose + 2);
            int32_t xq = fighter->projection_scale ? fighter->screen_x_q16
                                                   : (int32_t)(fighter->screen_x * 65536.0f);
            int32_t yq = fighter->projection_scale ? fighter->screen_y_q16
                                                   : (int32_t)(fighter->screen_y * 65536.0f);
            int raw_x = ((xq >> 8) + 128 - (int16_t)ki_fx_le16(pose) * facing * 256) >> 8;
            int raw_y = ((yq >> 8) + 128 + (int16_t)ki_fx_le16(pose + 2) * 256) >> 8;
            exact_selected_anchor = raw_x == x && raw_y == y;
        }
        f->draw_sky_platform_unity =
            exact_selected_anchor && width > 0 && left > 0 && right < 319 &&
            ki_scaled_sprite_frame_valid(pose, f->shadow_bytes, width, ki_fx_le16(pose + 6),
                                         &f->scaled_frame);
    }
    bool coliseum_eligible = false;
    if (coliseum_body_allowed && !ki_raw_prepare[player] && !surface_bgr &&
        !ki_feedback_region_mode && !visual_palette[player] && !visual_cinematic[player] &&
        !visual_clip[player] && !(visual_render_flags[player] & 1) && f->shadow_bytes >= 8) {
        const uint8_t *pose = view.pixels;
        const int direction = fighter->facing;
        const int origin_x = (int16_t)ki_shadow_le16(pose),
                  origin_y = (int16_t)ki_shadow_le16(pose + 2);
        const int x = (int)floorf(fighter->screen_x + 0.5f) - direction * origin_x;
        const int y = (int)floorf(fighter->screen_y + 0.5f) + origin_y;
        const int width = ki_shadow_le16(pose + 4), height = ki_shadow_le16(pose + 6);
        const int left = direction > 0 ? x : x - width + 1,
                  right = direction > 0 ? x + width - 1 : x;
        coliseum_eligible = (direction == 1 || direction == -1) && left > 0 && right < 319 &&
                            y >= height - 1 && y < 240;
        if (coliseum_eligible && player_palette_active[player]) {
            coliseum_eligible = selected_cache_anchor_origin(fighter, origin_x, origin_y, x, y);
        }
    }
    if (coliseum_eligible) {
        selected = player_palette_active[player];
    }
    if (f->coliseum_rdp_eligible == coliseum_eligible && f->group_offset == group->offset &&
        f->frame_offset == off && f->raw && ki_resolution_cache_match(player) && f->colors_valid &&
        f->selected_colors == selected) {
        f->raw = view.pixels;
        return;
    }
    uint64_t start = ki_ticks();
    const uint8_t *raw = view.pixels, *p = raw + 8;
    f->raw = raw;
    f->group_offset = group->offset;
    f->frame_offset = off;
    f->origin_x = (int16_t)ki_shadow_le16(raw);
    f->origin_y = (int16_t)ki_shadow_le16(raw + 2);
    f->width = ki_shadow_le16(raw + 4);
    f->height = ki_shadow_le16(raw + 6);
    f->run_count = f->color_count = 0;
    f->coliseum_rdp_eligible = coliseum_eligible;
    f->colors_valid = false;
    if (ki_raw_prepare[player] || f->draw_sky_platform_unity) {
        f->backend_frame = false;
        f->selected_colors = selected;
        ++ki_raw_prepare_skips;
        unsigned elapsed = ki_ticks_to_us(ki_ticks() - start);
        ki_fighters_last_decode_us += elapsed;
        ki_fighters_prepare_us += elapsed;
        return;
    }
    const uint16_t *cache_colors = selected ? player_colors[player] : palette_bgr[character];
    /* Same conversion as every original lookup, once for each palette entry.
     * Local scratch lasts only for a cache rebuild; no retained palette owner. */
    uint16_t rgba_lookup[128];
    for (unsigned i = 0; i < 128; ++i) {
        rgba_lookup[i] = cached_rgba(cache_colors[i]);
    }
    const KiFighterBodySource body = {raw, cache_colors, f->shadow_bytes, (unsigned)f->width,
                                      (unsigned)f->height};
    f->backend_frame = (!coliseum_body_stage || coliseum_eligible) &&
                       ki_platform_fighter_body_prepare(player, &body);
    if (f->backend_frame) {
        f->selected_colors = selected;
        f->colors_valid = true;
        ++palette_counts.rebuilds;
        if (selected) {
            ++palette_counts.selected_rebuilds;
        }
        unsigned elapsed = ki_ticks_to_us(ki_ticks() - start);
        ki_fighters_last_decode_us += elapsed;
        ki_fighters_prepare_us += elapsed;
        return;
    }
    /* A deferred or ineligible Coliseum pose can bypass the usual wait
     * in body_prepare. Finish any previous reader before caching colors. */
    ki_n64_retire_staged_body(player);
    for (int row = 0; row < f->height; ++row) {
        const uint8_t *end = p + *p;
        ++p;
        int x = 0;
        while (p < end) {
            unsigned flags = p[0], skip = p[1], n = p[2];
            x += skip;
            assert(n && f->run_count < KI_BODY_RUN_CAPACITY &&
                   f->color_count + n <= KI_BODY_COLOR_CAPACITY);
            SpriteRun *r = &f->runs[f->run_count++];
            *r = (SpriteRun){x,
                             row,
                             n,
                             flags,
                             f->color_count,
                             cache_colors[p[3] >> 1],
                             cache_colors[p[2 + n] >> 1],
                             0};
            for (unsigned j = 0; j < n; ++j) {
                f->colors[f->color_count++] = rgba_lookup[p[3 + j] >> 1];
            }
            x += n;
            p += 3 + n;
        }
        assert(p == end);
    }
    f->selected_colors = selected;
    f->colors_valid = true;
    ++palette_counts.rebuilds;
    if (selected) {
        ++palette_counts.selected_rebuilds;
    }
    unsigned elapsed = ki_ticks_to_us(ki_ticks() - start);
    ki_fighters_last_decode_us += elapsed;
    ki_fighters_prepare_us += elapsed;
}
