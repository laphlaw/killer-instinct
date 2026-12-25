/* The palette and scene-load commands declared in palette_commands.h. */

#include "core/render/palette_commands.h"
#include "core/stages.h"

static void publication(KiPaletteCommandResult *r, KiPalettePublication kind, uint32_t pc,
                        uint32_t address, uint32_t value) {
    r->last_publication = kind;
    r->publication_pc = pc;
    r->publication_address = address;
    r->publication_value = value;
}

KiPaletteCommandResult ki_palette_copy_row_projection(KiPaletteCommandState *state, uint32_t raw_gp,
                                                      KiPaletteRead64 read64, void *context) {
    KiPaletteCommandResult r = {0};
    r.raw_gp = raw_gp;
    r.selected_source = 0x88090100u + (raw_gp << 8);
    if (!state) {
        return r;
    }

    /* SW02010 precedes the first LD02018. */
    state->source_cache_359c8 = r.selected_source;
    publication(&r, KI_PALETTE_PUBLICATION_CACHE, 0x88002010u, 0x880359c8u, r.selected_source);
    for (unsigned group = 0; group < 32; ++group) {
        uint64_t word;
        r.source_pc = 0x88002018u;
        r.read_address = r.selected_source + group * 8u;
        if (!read64 || !read64(context, r.read_address, &word)) {
            r.status = KI_PALETTE_COMMAND_STOPPED;
            return r;
        }
        /* Update the scratch bytes only once their SD at 02020 has happened. */
        if (group == 0) {
            state->scratch_01 = (uint8_t)(word >> 8);
            publication(&r, KI_PALETTE_PUBLICATION_01, 0x88002020u, 0x88090001u, state->scratch_01);
        }
        if (group == 9) {
            state->scratch_49 = (uint8_t)(word >> 8);
            publication(&r, KI_PALETTE_PUBLICATION_49, 0x88002020u, 0x88090049u, state->scratch_49);
        }
        r.completed_groups = group + 1;
    }
    r.status = KI_PALETTE_COMMAND_COMPLETE;
    r.source_pc = 0x88002030u;
    return r;
}

static void stopped(KiPaletteCommandResult *r, uint32_t pc, uint32_t address) {
    r->status = KI_PALETTE_COMMAND_STOPPED;
    r->source_pc = pc;
    r->read_address = address;
}

static bool copy_words(KiPaletteCommandState *state, KiPaletteRead32 read32, void *context,
                       KiPaletteCommandResult *r, uint32_t load_pc, uint32_t store_pc) {
    for (unsigned group = 0; group < 64; ++group) {
        uint32_t word;
        r->source_pc = load_pc;
        r->read_address = r->selected_source + group * 4u;
        /* Unaligned or unreadable: stop. The arcade would fault; that is not modelled. */
        if ((r->read_address & 3u) || !read32 || !read32(context, r->read_address, &word)) {
            stopped(r, load_pc, r->read_address);
            return false;
        }
        if (group == 0) {
            state->scratch_01 = (uint8_t)(word >> 8);
            publication(r, KI_PALETTE_PUBLICATION_01, store_pc, 0x88090001u, state->scratch_01);
        }
        if (group == 18) {
            state->scratch_49 = (uint8_t)(word >> 8);
            publication(r, KI_PALETTE_PUBLICATION_49, store_pc, 0x88090049u, state->scratch_49);
        }
        r->completed_groups = group + 1;
    }
    return true;
}

KiPaletteCommandResult ki_palette_copy_pointer_projection(KiPaletteCommandState *state,
                                                          uint32_t raw_gp, KiPaletteRead32 read32,
                                                          void *context) {
    KiPaletteCommandResult r = {0};
    r.raw_gp = raw_gp;
    r.selected_source = raw_gp & ~7u;
    if (!state) {
        return r;
    }
    if (state->source_cache_359c8 != r.selected_source) {
        state->source_cache_359c8 = r.selected_source;
        publication(&r, KI_PALETTE_PUBLICATION_CACHE, 0x8801908cu, 0x880359c8u, r.selected_source);
        if (!copy_words(state, read32, context, &r, 0x88019098u, 0x880190a0u)) {
            return r;
        }
    }
    r.status = KI_PALETTE_COMMAND_COMPLETE;
    r.source_pc = 0x880190c8u;
    return r;
}

KiPaletteCommandResult ki_palette_copy_table_projection(KiPaletteCommandState *state,
                                                        uint32_t raw_gp,
                                                        KiPaletteReadTableBase359dc read_table_base,
                                                        void *table_context, KiPaletteRead32 read32,
                                                        void *context) {
    KiPaletteCommandResult r = {0};
    r.raw_gp = raw_gp;
    if (!state) {
        return r;
    }
    uint32_t table_base;
    r.source_pc = 0x880190e4u;
    r.read_address = 0x880359dcu;
    if (!read_table_base || !read_table_base(table_context, &table_base)) {
        stopped(&r, 0x880190e4u, 0x880359dcu);
        return r;
    }
    uint32_t entry_address = table_base + (raw_gp << 2);
    uint32_t source;
    r.source_pc = 0x880190fcu;
    r.read_address = entry_address;
    if ((entry_address & 3u) || !read32 || !read32(context, entry_address, &source)) {
        stopped(&r, 0x880190fcu, entry_address);
        return r;
    }
    r.selected_source = source; /*190D0 does not mask the table value.*/
    if (state->source_cache_359c8 != source) {
        state->source_cache_359c8 = source;
        publication(&r, KI_PALETTE_PUBLICATION_CACHE, 0x8801910cu, 0x880359c8u, source);
        if (!copy_words(state, read32, context, &r, 0x88019118u, 0x88019120u)) {
            return r;
        }
    }
    r.status = KI_PALETTE_COMMAND_COMPLETE;
    r.source_pc = 0x88019148u;
    return r;
}

KiPaletteCommandResult ki_palette_gray_projection(KiPaletteCommandState *state) {
    KiPaletteCommandResult r = {0};
    if (!state) {
        return r;
    }
    /*90048 is the36th halfword; four0421 increments precede its SH01B6C.*/
    uint16_t color = (uint16_t)(0x4210u + ((0x48u / 2u - 1u) / 8u) * 0x421u);
    state->scratch_49 = (uint8_t)(color >> 8);
    publication(&r, KI_PALETTE_PUBLICATION_49, 0x88001b6cu, 0x88090049u, state->scratch_49);
    r.completed_groups = 127;
    r.status = KI_PALETTE_COMMAND_COMPLETE;
    r.source_pc = 0x88001b88u;
    return r;
}

KiPaletteBodyResult ki_palette_body_projection(KiPaletteCommandState *state, uint8_t body_palette,
                                               KiPaletteRead64 read64, void *context) {
    KiPaletteBodyResult r = {0};
    r.body_palette = body_palette;
    r.base.status = KI_PALETTE_COMMAND_BAD_CONTEXT;
    if (!state) {
        return r;
    }
    if (body_palette == 0xffu) {
        r.route = KI_PALETTE_BODY_GRAY;
        r.base = ki_palette_gray_projection(state);
    } else {
        bool negative = (body_palette & 0x80u) != 0;
        r.route = negative ? KI_PALETTE_BODY_NEGATIVE_TAIL : KI_PALETTE_BODY_ROW;
        r.base =
            ki_palette_copy_row_projection(state, negative ? 67u : body_palette, read64, context);
        r.read_address = r.base.read_address;
        if (r.base.status != KI_PALETTE_COMMAND_COMPLETE) {
            r.status = r.base.status;
            r.source_pc = r.base.source_pc;
            return r;
        }
        if (negative) {
            uint32_t tail_source = 0x88090100u + ((uint32_t)(body_palette & 0x7fu) << 8);
            static const uint32_t offsets[2] = {0xf8u, 0xf0u};
            for (unsigned i = 0; i < 2; ++i) {
                uint64_t word;
                r.source_pc = i ? 0x88001bf0u : 0x88001be8u;
                r.read_address = tail_source + offsets[i];
                if (!read64 || !read64(context, r.read_address, &word)) {
                    r.status = KI_PALETTE_COMMAND_STOPPED;
                    return r;
                }
                r.tail[i] = (KiPaletteTailPublication){i ? 0x88001bf4u : 0x88001becu,
                                                       0x88090000u + offsets[i], word};
                r.completed_tail = i + 1;
            }
        }
    }
    r.status = KI_PALETTE_COMMAND_COMPLETE;
    r.source_pc = 0x88001bf8u;
    return r;
}

KiPaletteAssetLoadResult ki_palette_asset_load_projection(KiPaletteAssetLoadSlots *slots,
                                                          uint32_t raw_asset_index,
                                                          uint32_t load_base,
                                                          KiPaletteRead32 read32, void *context) {
    KiPaletteAssetLoadResult r = {0};
    r.raw_asset_index = raw_asset_index;
    r.load_base = load_base;
    r.descriptor_address = 0x8800d86cu + ((raw_asset_index << 3) + (raw_asset_index << 2));
    r.body_slot_address = 0x88090100u + (raw_asset_index << 2);
    r.secondary_slot_address = r.body_slot_address + 0x44u;
    if (!slots) {
        return r;
    }

    uint32_t word;
    r.source_pc = 0x8800d850u;
    r.read_address = r.descriptor_address + 8u;
    if (!read32 || !read32(context, r.read_address, &word)) {
        r.status = KI_PALETTE_COMMAND_STOPPED;
        return r;
    }
    r.descriptor_offset = word;
    r.completed_reads = 1;
    slots->secondary_base_90144 = load_base + word;
    r.last_publication = KI_PALETTE_ASSET_PUBLICATION_SECONDARY;
    r.publication_pc = 0x8800d858u;
    r.publication_address = r.secondary_slot_address;
    r.publication_value = slots->secondary_base_90144;

    r.source_pc = 0x8800d85cu;
    r.read_address = r.descriptor_address;
    if (!read32 || !read32(context, r.read_address, &word)) {
        r.status = KI_PALETTE_COMMAND_STOPPED;
        return r;
    }
    r.sector = word;
    r.completed_reads = 2;

    r.source_pc = 0x8800d860u;
    r.read_address = r.descriptor_address + 4u;
    if (!read32 || !read32(context, r.read_address, &word)) {
        r.status = KI_PALETTE_COMMAND_STOPPED;
        return r;
    }
    r.sectors = word;
    r.completed_reads = 3;
    /* SWD868 is the delay slot of outboundJ2D940. */
    slots->body_base_90100 = load_base;
    r.last_publication = KI_PALETTE_ASSET_PUBLICATION_BODY;
    r.publication_pc = 0x8800d868u;
    r.publication_address = r.body_slot_address;
    r.publication_value = load_base;
    r.status = KI_PALETTE_COMMAND_COMPLETE;
    r.source_pc = 0x8802d940u;
    return r;
}

KiPaletteSceneResult ki_palette_scene_root_projection(KiPaletteSceneRoot *owner, uint8_t stage,
                                                      KiPaletteRead32 read32, void *context) {
    KiPaletteSceneResult r = {0};
    r.stage = stage;
    r.table_address = 0x8800e848u + ((uint32_t)stage << 2);
    if (!owner) {
        return r;
    }

    uint32_t word;
    r.source_pc = 0x8800e784u;
    r.read_address = r.table_address;
    if ((r.read_address & 3u) || !read32 || !read32(context, r.read_address, &word)) {
        r.status = KI_PALETTE_COMMAND_STOPPED;
        return r;
    }
    r.selected_descriptor = word;
    r.completed_reads = 1;

    r.source_pc = 0x8800e78cu;
    r.read_address = r.selected_descriptor + 4u;
    if ((r.read_address & 3u) || !read32 || !read32(context, r.read_address, &word)) {
        r.status = KI_PALETTE_COMMAND_STOPPED;
        return r;
    }
    r.actor_count = word;
    r.completed_reads = 2;
    if (word != 2u) {
        owner->scene_root_9013c = 0x887f0000u;
        r.published_root = true;
        r.publication_pc = 0x8800e7a4u;
        r.publication_address = 0x8809013cu;
        r.publication_value = owner->scene_root_9013c;
    }
    r.status = KI_PALETTE_COMMAND_COMPLETE;
    r.source_pc = 0x8800e7a8u;
    return r;
}

KiPalettePendingLoadResult
ki_palette_pending_scene_load_projection(KiPalettePendingSceneLoad *owner,
                                         uint32_t requested_limit) {
    KiPalettePendingLoadResult r = {0};
    r.requested_limit = requested_limit;
    if (!owner) {
        return r;
    }

    uint32_t remaining = owner->remaining_sectors; /* LW D768 */
    if (remaining == 0u) {
        r.status = KI_PALETTE_COMMAND_COMPLETE;
        r.route = KI_PALETTE_PENDING_NO_PENDING;
        r.source_pc = 0x8800d7c0u; /* The JR (NOP in its delay slot); RA is not known. */
        return r;
    }
    uint32_t difference = remaining - requested_limit;
    uint32_t chunk = requested_limit;
    /* SUBU D774 followed by signed BGEZ D778, not unsigned minimum. */
    if (difference & 0x80000000u) {
        difference = 0;
        chunk = remaining;
    }
    owner->remaining_sectors = difference;                /* SW D78C */
    uint32_t destination = owner->next_destination;       /* LW D794 */
    uint32_t sector = owner->next_sector;                 /* LW D7A0 */
    owner->next_destination = destination + (chunk << 9); /* SW D7AC */
    owner->next_sector = sector + chunk;                  /* SW D7BC, outboundJ delay */

    r.load_destination = destination;
    r.sector = sector;
    r.sectors = chunk;
    r.status = KI_PALETTE_COMMAND_COMPLETE;
    r.route = KI_PALETTE_PENDING_OUTBOUND_PLAN;
    r.source_pc = 0x8802d940u;
    return r;
}

static void scene_init_publication(KiPaletteSceneInitResult *r, KiPaletteSceneInitPublication kind,
                                   uint32_t pc, uint32_t address, unsigned width, uint32_t value) {
    r->last_publication = kind;
    r->publication_pc = pc;
    r->publication_address = address;
    r->publication_width = width;
    r->publication_value = value;
}

KiPaletteSceneInitResult ki_palette_scene_init_projection(KiPaletteSceneInitState *state,
                                                          KiPaletteRead8 read8,
                                                          KiPaletteRead32 read32, void *context) {
    KiPaletteSceneInitResult r = {0};
    if (!state) {
        return r;
    }
    uint8_t stage = (uint8_t)state->stage_word; /* LBU E18C */
    r.incoming_stage = stage;
    if (stage == KI1_STAGE_COLISEUM) {
        state->stage_word = (state->stage_word & 0xffffff00u) | KI1_STAGE_CANYON;
        scene_init_publication(&r, KI_PALETTE_SCENE_INIT_STAGE, 0x8800e174u, 0x88086238u, 1, 5);
        state->variant = 1;
        scene_init_publication(&r, KI_PALETTE_SCENE_INIT_VARIANT, 0x8800e184u, 0x88034f3au, 1, 1);
    } else if (stage == KI1_STAGE_CANYON) {
        state->variant = 0;
        scene_init_publication(&r, KI_PALETTE_SCENE_INIT_VARIANT, 0x8800e1a8u, 0x88034f3au, 1, 0);
    }
    r.descriptor_address = 0x8800e22cu + ((uint32_t)stage << 4);
    uint8_t byte;
    r.source_pc = 0x8800e1bcu;
    r.read_address = r.descriptor_address + 12u;
    if (!read8 || !read8(context, r.read_address, &byte)) {
        r.status = KI_PALETTE_COMMAND_STOPPED;
        return r;
    }
    r.metadata_byte = byte;
    r.completed_reads = 1;
    state->metadata_byte = byte;
    scene_init_publication(&r, KI_PALETTE_SCENE_INIT_BYTE, 0x8800e1c4u, 0x880884e4u, 1, byte);

    uint32_t word;
    r.source_pc = 0x8800e1c8u;
    r.read_address = r.descriptor_address + 8u;
    if (!read32 || !read32(context, r.read_address, &word)) {
        r.status = KI_PALETTE_COMMAND_STOPPED;
        return r;
    }
    r.metadata_count = word;
    r.completed_reads = 2;
    r.source_pc = 0x8800e1ccu;
    r.read_address = r.descriptor_address + 4u;
    if (!read32 || !read32(context, r.read_address, &word)) {
        r.status = KI_PALETTE_COMMAND_STOPPED;
        return r;
    }
    r.metadata_sector = word;
    r.completed_reads = 3;
    r.source_pc = 0x8800e1d0u;
    r.read_address = r.descriptor_address;
    if (!read32 || !read32(context, r.read_address, &word)) {
        r.status = KI_PALETTE_COMMAND_STOPPED;
        return r;
    }
    r.metadata_destination = word;
    r.completed_reads = 4;

    state->pending.remaining_sectors = r.metadata_count;
    scene_init_publication(&r, KI_PALETTE_SCENE_INIT_REMAINING, 0x8800e1d8u, 0x88087b30u, 4,
                           r.metadata_count);
    state->pending.next_sector = r.metadata_sector;
    scene_init_publication(&r, KI_PALETTE_SCENE_INIT_SECTOR, 0x8800e1e0u, 0x88087b28u, 4,
                           r.metadata_sector);
    r.requested_limit = 0xc350u;
    state->pending.next_destination = r.metadata_destination;
    scene_init_publication(&r, KI_PALETTE_SCENE_INIT_DESTINATION, 0x8800e1f0u, 0x88087b2cu, 4,
                           r.metadata_destination);
    r.status = KI_PALETTE_COMMAND_COMPLETE;
    r.source_pc = 0x8800d764u;
    return r;
}
