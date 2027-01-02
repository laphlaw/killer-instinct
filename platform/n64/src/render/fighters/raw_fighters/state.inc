/* Start, palettes, reset and per-tick visual state. Private section of raw_fighters.c. */

const KiFighterGroup *ki_fighter_body_group(unsigned character, unsigned group) {
    return &body_rows[body_base[character] + body_index[character][group]];
}

const KiFighterGroup *ki_fighter_glow_group(unsigned character, unsigned group) {
    return &glow_rows[glow_base[character] + glow_index[character][group]];
}

void ki_fighters_init(void) {
    surface_bgr = 0; /* Cached body colors always use the ordinary RGBA format. */
    uint64_t start = ki_ticks();
    uint8_t header[16], palettes[KI_FIGHTER_ASSET_CHARACTERS * 256];
    if (!(ki_n64_fighter_bank_open(&body_bank, "/fighter-stream.bin", KI_BODY_STREAM_BYTES) &&
          ki_n64_fighter_bank_read(&body_bank, 0, header, sizeof header) &&
          ki_n64_fighter_bank_read(&body_bank, sizeof header, palettes, sizeof palettes))) {
        ki_n64_fatal("Fighter body bank unavailable");
    }
    ki_assert(!memcmp(header, "KIFB", 4) && be32(header + 4) == KI_FIGHTER_ASSET_VERSION &&
                  be32(header + 8) == KI_FIGHTER_ASSET_CHARACTERS &&
                  be32(header + 12) == KI_BODY_STREAM_BYTES,
              "Incompatible fighter body bank");
    for (unsigned p = 0; p < KI_FIGHTER_ASSET_CHARACTERS; ++p) {
        for (unsigned i = 0; i < 128; ++i) {
            unsigned c = be16(palettes + p * 256 + i * 2) & 0x7fff;
            palette_bgr[p][i] = c;
            palette_rgba[p][i] = from_bgr(c);
        }
    }
    unsigned effect_resident_bytes;
    uint8_t effect_header[16], gradients[14 * 64];
    if (!(ki_n64_fighter_bank_open(&effect_bank, "/fighter-effects.bin", KI_EFFECT_STREAM_BYTES) &&
          ki_n64_fighter_bank_read(&effect_bank, 0, effect_header, sizeof effect_header) &&
          ki_n64_fighter_bank_read(&effect_bank, sizeof effect_header, gradients,
                                   sizeof gradients))) {
        ki_n64_fatal("Fighter effect bank unavailable");
    }
    ki_assert(!memcmp(effect_header, "KIFE", 4) &&
                  be32(effect_header + 4) == KI_FIGHTER_ASSET_VERSION &&
                  be32(effect_header + 8) == KI_FIGHTER_ASSET_CHARACTERS &&
                  be32(effect_header + 12) == KI_EFFECT_STREAM_BYTES,
              "Incompatible fighter effect bank");
    for (unsigned p = 0; p < 14; ++p) {
        for (unsigned i = 0; i < 32; ++i) {
            effect_palettes[p][i] = be16(gradients + p * 64 + i * 2) & 0x7fff;
        }
    }
    effect_group_capacity = 0;
    for (unsigned p = 0; p < KI_FIGHTER_ASSET_CHARACTERS; ++p) {
        for (unsigned i = 0; i < 200; ++i) {
            const KiFighterGroup *g = ki_fighter_glow_group(p, i);
            ki_assert(g->offset <= KI_EFFECT_STREAM_BYTES &&
                          g->bytes <= KI_EFFECT_STREAM_BYTES - g->offset,
                      "Fighter effect group exceeds bank");
            if (g->bytes > effect_group_capacity) {
                effect_group_capacity = g->bytes;
            }
        }
    }
    const unsigned glow_capacity =
        KI_N64_CINEMATIC_GLOW_FULL_READ_BYTES > KI_EFFECT_FRAME_LINES * KI_EFFECT_FRAME_BYTES
            ? KI_N64_CINEMATIC_GLOW_FULL_READ_BYTES
            : KI_EFFECT_FRAME_LINES * KI_EFFECT_FRAME_BYTES;
    if (effect_group_capacity < glow_capacity) {
        effect_group_capacity = glow_capacity;
    }
    for (unsigned p = 0; p < KI_FIGHTER_ASSET_CHARACTERS; ++p) {
        for (unsigned i = 0; i < 25; ++i) {
            const KiFighterGroup *g = &ki_cinematics[p][i].glow;
            ki_assert(g->offset <= KI_EFFECT_STREAM_BYTES &&
                          g->bytes <= KI_EFFECT_STREAM_BYTES - g->offset,
                      "Cinematic effect group exceeds bank");
        }
    }
    assert(effect_group_capacity);
    for (unsigned i = 0; i < KI_FIGHTER_EFFECT_CACHE_SLOTS; ++i) {
        effect_slots[i].data = malloc(effect_group_capacity);
        assert(effect_slots[i].data);
    }
    effect_resident_bytes =
        KI_FIGHTER_EFFECT_CACHE_SLOTS * effect_group_capacity + sizeof(effect_slots);
    /* The linked 3D toolkit leaves less contiguous boot heap. Reserve the
     * cinema decoder and effect workspace before the uniform body slots. */
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned i = 0; i < group_slots; ++i) {
            slots[p][i].data = malloc(BODY_SLOT_BYTES);
            assertf(slots[p][i].data, "Cannot allocate fighter group cache %u:%u (%u bytes)", p, i,
                    BODY_SLOT_BYTES);
        }
    }
    ki_fighters_bytes = 2 * group_slots * BODY_SLOT_BYTES + effect_resident_bytes +
                        sizeof(palette_bgr) + sizeof(palette_rgba) + sizeof(effect_palettes) +
                        sizeof(player_colors) + sizeof(player_gradients) +
                        sizeof(player_palette_active);
    policy_fighter_initialized = true;
    ki_fighters_run_bytes = sizeof(frames);
    ki_fighters_load_us = ki_ticks_to_us(ki_ticks() - start);
}

void ki_fighters_palette(unsigned player, const uint16_t colors[128], const uint16_t gradient[32]) {
    assert(player < 2);
    if (frames[player].selected_colors) {
        frames[player].colors_valid = false;
    }
    player_palette_active[player] = colors && gradient;
    if (player_palette_active[player]) {
        memcpy(player_colors[player], colors, sizeof player_colors[player]);
        memcpy(player_gradients[player], gradient, sizeof player_gradients[player]);
    }
}

static const KiEffectsState *ultra_effects;

bool ki_n64_ultra_active(const KiEffectsState *state) {
    return state == ultra_effects;
}

void ki_fighters_reset(void) {
    visual_finishing = NULL;
    ultra_effects = NULL;
    memset(visual_render_flags, 0, sizeof visual_render_flags);
    memset(visual_glow_phase, 0, sizeof visual_glow_phase);
    memset(visual_cinematic, 0, sizeof(visual_cinematic));
    memset(visual_clip, 0, sizeof(visual_clip));
    memset(visual_palette, 0, sizeof(visual_palette));
    for (unsigned p = 0; p < 2; ++p) {
        ki_animation_reset(&animation[p], p);
        visual_group[p] = animation[p].group;
        visual_frame[p] = animation[p].frame;
        visual_glow[p] = 0;
    }
}

void ki_fighters_tick(const KiSimulation *sim) {
    visual_finishing = NULL;
    ultra_effects = NULL;
    memset(visual_render_flags, 0, sizeof visual_render_flags);
    memset(visual_glow_phase, 0, sizeof visual_glow_phase);
    memset(visual_cinematic, 0, sizeof(visual_cinematic));
    memset(visual_clip, 0, sizeof(visual_clip));
    memset(visual_palette, 0, sizeof(visual_palette));
    for (unsigned p = 0; p < 2; ++p) {
        visual_glow_override[p] = 0;
        const KiFighter *f = &sim->fighters[p];
        visual_character[p] = f->character;
        ki_animation_tick(&animation[p], p, f);
        visual_group[p] = f->action_visual ? f->action_group : animation[p].group;
        visual_frame[p] = f->action_visual ? f->action_frame : animation[p].frame;
        visual_glow[p] =
            f->action_visual
                ? f->action_glow
                : (f->animation >= KI_ANIM_CROUCH ? f->motion_glow
                   : f->character == KI_CHARACTER_CINDER
                       ? (visual_group[p] ? visual_group[p] : 199)
                       : ((f->character == 1 || f->character == 4) && visual_group[p] == 1 ? 1
                                                                                           : 0));
    }
}

void ki_fighters_present(const KiGame *g) {
    visual_finishing = &g->combat.finishing;
    ultra_effects = g->combat.announcer.ultra_mode == 1 ? &g->effects : NULL;
    for (unsigned p = 0; p < 2; ++p) {
        KiFighterVisual v = ki_game_visual(g, p);
        visual_group[p] = v.group;
        visual_frame[p] = v.frame;
        visual_glow[p] = v.glow;
        visual_clip[p] = g->combat.commands[p].body_clip;
        visual_render_flags[p] = g->combat.commands[p].render_flags;
        visual_glow_phase[p] = g->combat.commands[p].glow_phase;
        visual_glow_override[p] = g->combat.commands[p].glow_override;
        visual_palette[p] =
            g->combat.commands[p].morph_character ? g->combat.commands[p].body_palette : 0;
        visual_cinematic[p] =
            v.group < 200 ? g->combat.finishing.groups[g->simulation.fighters[p].character][v.group]
                          : 0;
    }
}

unsigned ki_fighter_group(unsigned p) {
    return visual_group[p];
}
