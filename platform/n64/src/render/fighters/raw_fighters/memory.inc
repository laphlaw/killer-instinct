/* Cache leases and the body group memory policy. Private section of raw_fighters.c. */

static bool group_cache_leased;

void ki_n64_fighter_selection_acquire(uint16_t *backdrops[4]) {
    _Static_assert(BODY_SLOT_BYTES >= 320 * 240 * sizeof(uint16_t) + 15,
                   "A fighter slot must hold an entire backdrop");
    assertf(policy_fighter_initialized && !group_cache_leased && !selection_cache_leased,
            "Fighter selection workspace unavailable");
    rspq_wait();
    if (ki_n64_coliseum_retire_body_borrows) {
        ki_n64_coliseum_retire_body_borrows();
    }
    memset(frames, 0, sizeof frames);
    memset(ki_raw_prepare, 0, sizeof ki_raw_prepare);
    for (unsigned i = 0; i < 4; ++i) {
        GroupSlot *slot = &slots[i / 2][i % 2];
        *slot = (GroupSlot){.data = slot->data};
        backdrops[i] = (uint16_t *)(((uintptr_t)slot->data + 15) & ~(uintptr_t)15);
    }
    selection_cache_leased = true;
}

void ki_n64_fighter_selection_release(void) {
    /* The selection copy waits for its RSP transfer before returning. */
    selection_cache_leased = false;
}

bool ki_n64_fighter_movie_workspace_lent(void) {
    return group_cache_leased;
}

void ki_n64_fighter_movie_workspace(bool borrow) {
    if (!policy_fighter_initialized || group_cache_leased == borrow) {
        return;
    }
    if (borrow) {
        assertf(!selection_cache_leased, "Character select still owns movie workspace");
        rspq_wait();
        if (ki_n64_coliseum_retire_body_borrows) {
            ki_n64_coliseum_retire_body_borrows();
        }
        memset(frames, 0, sizeof frames);
        memset(ki_raw_prepare, 0, sizeof ki_raw_prepare);
        ki_n64_fighter_bank_workspace(false);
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
    } else {
        /* Restore the larger decoder before the smaller effect slot. */
        if (!ki_n64_fighter_bank_workspace(true)) {
            ki_n64_fatal("Cannot restore cinematic decoder");
        }
        for (unsigned p = 0; p < 2; ++p) {
            for (unsigned i = 0; i < group_slots; ++i) {
                slots[p][i].data = malloc(BODY_SLOT_BYTES);
                assertf(slots[p][i].data, "Cannot restore fighter group cache");
            }
        }
        effect_slots[0].data = malloc(effect_group_capacity);
        assertf(effect_slots[0].data, "Cannot restore fighter effects");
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
    if (group_cache_leased) {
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
    memset(frames, 0, sizeof frames);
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
