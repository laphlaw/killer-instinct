/* Cache leases and the body group memory policy. Private section of raw_fighters.c. */

static bool group_cache_leased;
static uint16_t *selection_backdrops[4];

const KiN64FighterBank *ki_n64_fighter_bank(bool glow) {
    return glow ? &effect_bank : &body_bank;
}

void *ki_n64_fighter_clock_acquire(unsigned bytes) {
    return ki_n64_workspace_clock_acquire(&fighter_workspace, bytes);
}

void ki_n64_fighter_clock_release(void) {
    ki_n64_workspace_clock_release(&fighter_workspace);
}

/* Prime the same partial body slot the next draw will request. Nothing
 * points into that slot after the clock has counted this sprite's rows.
 * Do not use the painter's tolerant end-marker fallback for a clock. */
const uint8_t *ki_n64_fighter_clock_frame(unsigned player, unsigned character, unsigned index,
                                          unsigned frame, unsigned *bytes) {
    if (!fighter_workspace.clock || group_cache_leased || player >= 2 ||
        character >= KI_FIGHTER_ASSET_CHARACTERS || index >= 200 || !bytes) {
        return NULL;
    }
    const KiFighterGroup *g = ki_fighter_body_group(character, index);
    unsigned header = 8 + 4 * g->frames;
    if (!frame || frame > g->frames || g->frames > UINT8_MAX || header > g->bytes ||
        g->bytes > BODY_SLOT_BYTES || g->offset > body_bank.raw_bytes ||
        g->bytes > body_bank.raw_bytes - g->offset) {
        return NULL;
    }
    GroupSlot *slot = group_lookup(player, g, false);
    if (slot->group->bytes != g->bytes || slot->group->frames != g->frames) {
        return NULL;
    }
    if (!slot->header_ready) {
        if (!group_read_to(player, slot, 0, 0, header)) {
            return NULL;
        }
        slot->header_ready = true;
    }
    unsigned off;
    unsigned len = ki_fighter_frame_span(slot->data, g->frames, g->bytes, frame, &off);
    if (!len) {
        return NULL;
    }
    unsigned bit = frame - 1;
    if (!slot->full && !(slot->loaded[bit >> 5] & (1u << (bit & 31)))) {
        if (!group_read_to(player, slot, off, off, len)) {
            return NULL;
        }
        slot->loaded[bit >> 5] |= 1u << (bit & 31);
    }
    *bytes = len;
    return slot->data + off;
}

static void retire_workspace(void) {
    assertf(ki_n64_workspace_can_lend(&fighter_workspace), "Fighter workspace is busy");
    rspq_wait();
    if (ki_n64_coliseum_retire_body_borrows) {
        ki_n64_coliseum_retire_body_borrows();
    }
    ki_n64_body_textures_bind(NULL);
    free(body_textures);
    body_textures = NULL;
    free(frames);
    frames = NULL;
    free(fighter_workspace.scratch);
    fighter_workspace.scratch = NULL;
    memset(ki_raw_prepare, 0, sizeof ki_raw_prepare);
    ki_effect_frame_release(&effect_frame_cache);
    ki_thunder_glow_cached_pose = NULL;
    frost_resident = false;
    free(effect_slots[0].data);
    effect_slots[0] = (GroupSlot){0};
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned i = 0; i < group_slots; ++i) {
            free(slots[p][i].data);
            slots[p][i] = (GroupSlot){0};
        }
    }
    ki_n64_fighter_bank_workspace(false);
}

static void restore_workspace(void) {
    allocate_fighter_workspace();
    if (!ki_n64_fighter_bank_workspace(true)) {
        ki_n64_fatal("Cannot restore cinematic decoder");
    }
}

void ki_n64_fighter_selection_acquire(uint16_t *backdrops[4]) {
    retire_workspace();
    for (unsigned i = 0; i < 4; ++i) {
        backdrops[i] = selection_backdrops[i] = memalign(16, KI_N64_BACKDROP_BYTES);
        assertf(backdrops[i], "Cannot allocate selection backdrop %u", i);
    }
}

void ki_n64_fighter_selection_release(void) {
    /* The selection copy waits for its RSP transfer before returning. */
    assert(selection_backdrops[0]);
    for (unsigned i = 0; i < 4; ++i) {
        free(selection_backdrops[i]);
        selection_backdrops[i] = NULL;
    }
    restore_workspace();
}

bool ki_n64_fighter_movie_workspace_lent(void) {
    return group_cache_leased;
}

void ki_n64_fighter_movie_workspace(bool borrow) {
    if (!policy_fighter_initialized || group_cache_leased == borrow) {
        return;
    }
    if (borrow) {
        retire_workspace();
    } else {
        restore_workspace();
    }
    group_cache_leased = borrow;
}

static unsigned policy_fighter_error;
extern unsigned ki_n64_audio_cache_pages_get(void);

unsigned ki_n64_fighter_group_slots_get(void) {
    return group_slots;
}

unsigned ki_n64_fighter_policy_error(void) {
    return policy_fighter_error;
}

bool ki_n64_fighter_group_slots_set(unsigned n, unsigned reserve) {
    policy_fighter_error = 0;
    if (n != 2 && n != 3) {
        policy_fighter_error = 1;
        return false;
    }
    if (n == 3 && ki_n64_audio_cache_pages_get() == 64) {
        policy_fighter_error = 2;
        return false;
    }
    if (!policy_fighter_initialized) {
        policy_fighter_error = 3;
        return false;
    }
    if (n == group_slots) {
        return true;
    }
    if (!ki_n64_workspace_can_lend(&fighter_workspace)) {
        policy_fighter_error = 4;
        return false;
    }
    uint8_t *added[2] = {NULL, NULL};
    if (n == 3) {
        heap_stats_t h;
        sys_get_heap_stats(&h);
        if (h.free < 0 || 2 * BODY_SLOT_BYTES > (unsigned)h.free ||
            reserve > (unsigned)h.free - 2 * BODY_SLOT_BYTES) {
            policy_fighter_error = 4;
            return false;
        }
        for (unsigned p = 0; p < 2; ++p) {
            if (!(added[p] = malloc(BODY_SLOT_BYTES))) {
                free(added[0]);
                free(added[1]);
                policy_fighter_error = 4;
                return false;
            }
        }
    }
    /* All hardware users are fenced by caller. No prepared raw pointer survives. */
    if (ki_n64_coliseum_retire_body_borrows) {
        ki_n64_coliseum_retire_body_borrows();
    }
    memset(frames, 0, FIGHTER_FRAME_CACHE_BYTES);
    memset(ki_raw_prepare, 0, sizeof ki_raw_prepare);
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned i = 0; i < group_slots; ++i) {
            uint8_t *d = slots[p][i].data;
            memset(&slots[p][i], 0, sizeof slots[p][i]);
            slots[p][i].data = d;
        }
        if (n == 2) {
            free(slots[p][2].data);
            memset(&slots[p][2], 0, sizeof slots[p][2]);
        } else {
            slots[p][2].data = added[p];
        }
    }
    ki_fighters_bytes =
        ki_fighters_bytes - 2 * group_slots * BODY_SLOT_BYTES + 2 * n * BODY_SLOT_BYTES;
    group_slots = n;
    return true;
}
