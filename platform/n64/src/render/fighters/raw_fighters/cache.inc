/* Body and effect group slots, frame caches and asset reads. Private section of raw_fighters.c. */

typedef struct {
    const KiFighterGroup *group;
    uint8_t *data;
    unsigned stamp, glow_pose;
    bool header_ready, full, impact_ready;
    uint32_t loaded[16];
    KiN64CinematicWindow window;
} GroupSlot;

static GroupSlot slots[2][GROUP_SLOTS];
static KiN64FighterWorkspace fighter_workspace;
static GroupSlot effect_slots[KI_FIGHTER_EFFECT_CACHE_SLOTS];
#include "platform/n64/src/render/effects/effect_frame_cache.h"
static KiEffectFrameCache effect_frame_cache;
/* Thunder's decoded pose and Glacius's frost share the bytes above the frame-cache lines. */
static bool frost_resident;
#include "platform/n64/src/render/effects/large_fighter_glow.h"
#include "platform/n64/src/render/effects/thunder_glow.h"
typedef KiFighterBodyRun SpriteRun;

typedef struct {
    const uint8_t *raw;
    uint32_t group_offset, frame_offset, shadow_bytes;
    KiScaledSpriteFrame scaled_frame;
    bool draw_sky_platform_unity;
    int origin_x, origin_y, width, height;
    unsigned run_count, color_count;
    bool backend_frame, coliseum_rdp_eligible;
    /* Selected bytes depend on the copied palette; default bytes do not. */
    bool colors_valid, selected_colors;
    SpriteRun runs[KI_BODY_RUN_CAPACITY];

    /* A backend frame uses the texture or draws directly from raw. Only
     * the software painter builds cached colors, after retiring staged DMA. */
    union {
        uint16_t colors[KI_BODY_COLOR_CAPACITY];
        _Alignas(16) uint8_t staging[KI_BODY_STAGE_BYTES + KI_BODY_STAGE_PAD];
    };
} FrameCache;

static FrameCache *frames;

enum { FIGHTER_FRAME_CACHE_BYTES = 2 * sizeof(FrameCache) };

static KiN64BodyTexture *body_textures;

/* The movie decoder can leave several holes in the heap. Restore the
 * larger body slots before the smaller aligned transient allocations. */
static void allocate_fighter_workspace(void) {
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned i = 0; i < group_slots; ++i) {
            slots[p][i].data = malloc(BODY_SLOT_BYTES);
            assertf(slots[p][i].data, "Cannot allocate fighter body slot %u:%u", p, i);
        }
    }
    fighter_workspace.scratch = memalign(16, KI_N64_CLOCK_SCRATCH_BYTES);
    frames = memalign(16, FIGHTER_FRAME_CACHE_BYTES);
    body_textures = memalign(16, 2 * sizeof *body_textures);
    effect_slots[0].data = malloc(effect_group_capacity);
    assertf(fighter_workspace.scratch && frames && body_textures && effect_slots[0].data,
            "Cannot allocate fighter frame, texture, effect or clock workspace");
    memset(frames, 0, FIGHTER_FRAME_CACHE_BYTES);
    ki_n64_body_textures_bind(body_textures);
}

uint8_t *ki_n64_body_staging(unsigned player) {
    return frames[player].staging;
}

void ki_n64_coliseum_retire_body_borrows(void) __attribute__((weak));
void ki_n64_retire_borrowed_body(unsigned player) __attribute__((weak));

bool ki_n64_coliseum_body_may_borrow(unsigned player, const uint8_t *raw, unsigned bytes) {
    if (player >= 2 || frames[player].raw != raw || frames[player].shadow_bytes != bytes) {
        return false;
    }
    const uintptr_t pointer = (uintptr_t)raw;
    for (unsigned i = 0; i < group_slots; ++i) {
        const GroupSlot *slot = &slots[player][i];
        if (!slot->group || slot->group->offset != frames[player].group_offset) {
            continue;
        }
        const uintptr_t base = (uintptr_t)slot->data;
        /* DMA aligns its first read down and can fetch a full 272-byte
         * packet at the beginning of the last validated source row. */
        if (pointer >= base + 8 && pointer - base <= BODY_SLOT_BYTES &&
            bytes + BODY_ROW_READ_BYTES <= BODY_SLOT_BYTES - (pointer - base)) {
            return true;
        }
    }
    return false;
}

static struct {
    unsigned frames, rebuilds, selected_rebuilds, selected_cached, selected_raw, invalid, anchor;
} palette_counts;

static uint16_t cached_rgba(unsigned v) {
    return ((v & 31) << 11) | ((v & 992) << 1) | ((v >> 9) & 62) | 1;
}

/* The raw painter uses q16->q8 before rounding; retain it when the cached
 * float anchor would differ, including caller-supplied inconsistent positions. */
static bool selected_cache_anchor_origin(const KiFighter *f, int origin_x, int origin_y, int x,
                                         int y) {
    if (f->facing != 1 && f->facing != -1) {
        return false;
    }
    int32_t xq = f->projection_scale ? f->screen_x_q16 : (int32_t)(f->screen_x * 65536.0f);
    int32_t yq = f->projection_scale ? f->screen_y_q16 : (int32_t)(f->screen_y * 65536.0f);
    int64_t rx = (int64_t)(xq >> 8) * 16 + 2048 - (int64_t)f->facing * origin_x * 4096;
    int64_t ry = (int64_t)(yq >> 8) * 16 + 2048 + (int64_t)origin_y * 4096;
    return rx >= INT32_MIN && rx <= INT32_MAX && ry >= INT32_MIN && ry <= INT32_MAX &&
           (rx >> 12) == x && (ry >> 12) == y;
}

static inline uint16_t from_bgr(unsigned v) {
    if (surface_bgr) {
        return (uint16_t)v;
    }
    return ((v & 31) << 11) | ((v & 992) << 1) | ((v >> 9) & 62) | 1;
}

static inline unsigned to_bgr(unsigned v) {
    if (surface_bgr) {
        return v;
    }
    return ((v >> 11) & 31) | ((v >> 1) & 992) | ((v & 62) << 9);
}

static inline unsigned be16(const uint8_t *p) {
    return ((unsigned)p[0] << 8) | p[1];
}

static inline unsigned be32(const uint8_t *p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

static inline unsigned le32(const uint8_t *p) {
    return p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static inline unsigned blend(unsigned src, unsigned dst, unsigned c) {
    return ki_fighter_body_blend(src, dst, c);
}

static GroupSlot *group_lookup(unsigned player, const KiFighterGroup *group, bool protect_pose) {
    assertf(frames, "Fighter cache is not active");
    GroupSlot *victim = NULL;
    for (unsigned i = 0; i < group_slots; ++i) {
        GroupSlot *s = &slots[player][i];
        /* Two windows can refer to the same animation. A projectile copying
         * a different pose must not overwrite the prepared fighter's pixels. */
        bool pinned =
            s->group && (uintptr_t)frames[player].raw - (uintptr_t)s->data < BODY_SLOT_BYTES;
        if (pinned && protect_pose) {
            continue;
        }
        if (s->group && s->group->offset == group->offset) {
            s->stamp = ++serial;
            return s;
        }
        if (!pinned && (!victim || !s->group || s->stamp < victim->stamp)) {
            victim = s;
        }
    }
    assert(victim);
    victim->window = (KiN64CinematicWindow){0};
    victim->glow_pose = 0;
    victim->impact_ready = false;
    victim->group = group;
    victim->stamp = ++serial;
    victim->full = victim->header_ready = false;
    memset(victim->loaded, 0, sizeof victim->loaded);
    ++ki_fighters_cache_misses;
    return victim;
}

static bool group_read_to(unsigned player, GroupSlot *s, unsigned offset, unsigned target,
                          unsigned bytes) {
    /* Body DMA can read past the final row into padding owned by this player. */
    if (ki_n64_retire_borrowed_body) {
        ki_n64_retire_borrowed_body(player);
    }
    if (offset > s->group->bytes || bytes > s->group->bytes - offset || target > BODY_SLOT_BYTES ||
        bytes > BODY_SLOT_BYTES - target) {
        return false;
    }
    uint64_t start = ki_ticks();
    const unsigned at = s->group->offset + offset;
    if (!ki_n64_fighter_bank_read(&body_bank, at, s->data + target, bytes)) {
        return false;
    }
    unsigned elapsed = ki_ticks_to_us(ki_ticks() - start);
    ki_fighters_last_transfer_us += elapsed;
    ki_fighters_last_transfer_bytes += bytes;
    ki_fighters_transfer_total_bytes += bytes;
    if (elapsed > ki_fighters_max_transfer_us) {
        ki_fighters_max_transfer_us = elapsed;
    }
    return true;
}

static void group_read(unsigned player, GroupSlot *slot, unsigned offset, unsigned bytes) {
    if (!group_read_to(player, slot, offset, offset, bytes)) {
        ki_n64_fatal("Fighter group read failed");
    }
}

static const uint8_t *load_group(unsigned player, const KiFighterGroup *group) {
    ki_assert(group->bytes <= BODY_SLOT_BYTES, "Body group exceeds lossless cache capacity");
    GroupSlot *s = group_lookup(player, group, false);
    if (!s->full) {
        group_read(player, s, 0, group->bytes);
        s->full = s->header_ready = true;
    }
    return s->data;
}

/* An effect group is consumed synchronously before another lookup. Keep the
 * complete original packed group; eviction affects transfers, never pixels or
 * animation. Platforms without a cache budget retain the resident bank. */
static const uint8_t *load_effect_group(const KiFighterGroup *group) {
    ki_effect_frame_release(&effect_frame_cache);
    ki_assert(group->bytes && group->bytes <= effect_group_capacity,
              "Fighter effect exceeds lossless cache capacity");
    GroupSlot *victim = &effect_slots[0];
    for (unsigned i = 0; i < KI_FIGHTER_EFFECT_CACHE_SLOTS; ++i) {
        GroupSlot *s = &effect_slots[i];
        if (s->group && s->group->offset == group->offset && s->group->bytes == group->bytes) {
            s->stamp = ++serial;
            return s->data;
        }
        if (!s->group || s->stamp < victim->stamp) {
            victim = s;
        }
    }
    uint64_t start = ki_ticks();
    if (group->bytes > KI_THUNDER_GLOW_PREFIX) {
        ki_thunder_glow_cached_pose = NULL;
        frost_resident = false;
    }
    if (!ki_n64_fighter_bank_read(&effect_bank, group->offset, victim->data, group->bytes)) {
        ki_n64_fatal("Fighter effect group read failed");
    }
    unsigned elapsed = ki_ticks_to_us(ki_ticks() - start);
    ki_fighters_last_transfer_us += elapsed;
    ki_fighters_last_transfer_bytes += group->bytes;
    ki_fighters_transfer_total_bytes += group->bytes;
    ++ki_fighters_cache_misses;
    if (elapsed > ki_fighters_max_transfer_us) {
        ki_fighters_max_transfer_us = elapsed;
    }
    victim->glow_pose = 0;
    victim->impact_ready = false;
    victim->group = group;
    victim->stamp = ++serial;
    return victim->data;
}

static unsigned frame_offset(const uint8_t *raw, unsigned frame, unsigned count) {
    if (!frame) {
        frame = 1;
    }
    if (frame > count) {
        frame = count;
    }
    unsigned size = le32(raw + 4), off = le32(raw + 4 + frame * 4);
    while (off == size && frame > 1) {
        off = le32(raw + 4 + (--frame) * 4);
    }
    assert(off < size);
    return off;
}

static bool read_fighter_effect(const KiN64FighterBank *bank, uint32_t offset, void *target,
                                unsigned bytes) {
    uint64_t start = ki_ticks();
    if (!ki_n64_fighter_bank_read(bank, offset, target, bytes)) {
        return false;
    }
    unsigned elapsed = ki_ticks_to_us(ki_ticks() - start);
    ki_fighters_last_transfer_us += elapsed;
    ki_fighters_last_transfer_bytes += bytes;
    ki_fighters_transfer_total_bytes += bytes;
    ++ki_fighters_cache_misses;
    if (elapsed > ki_fighters_max_transfer_us) {
        ki_fighters_max_transfer_us = elapsed;
    }
    return true;
}

static bool read_effect_frame(uint32_t offset, void *target, unsigned bytes) {
    return read_fighter_effect(&effect_bank, offset, target, bytes);
}

static bool read_body_effect(uint32_t offset, void *target, unsigned bytes) {
    return read_fighter_effect(&body_bank, offset, target, bytes);
}

/* The caller draws the pose before the next effect lookup. A line fill can
 * overwrite the whole-group owner's data even when the read fails. */
static const uint8_t *cached_effect_frame(const KiFighterGroup *group, unsigned frame,
                                          unsigned group_limit, KiEffectFrameRead read) {
    GroupSlot *storage = &effect_slots[0];
    const uint8_t *raw = ki_effect_frame_lookup(&effect_frame_cache, storage->data,
                                                effect_group_capacity, group->offset, group->bytes,
                                                group->frames, frame, group_limit, read);
    if (effect_frame_cache.borrowed) {
        storage->group = NULL;
    }
    return raw;
}

static const uint8_t *load_effect_frame(const KiFighterGroup *group, unsigned frame) {
    GroupSlot *storage = &effect_slots[0];
    if (storage->group && storage->group->offset == group->offset &&
        storage->group->bytes == group->bytes) {
        return storage->data + frame_offset(storage->data, frame, group->frames);
    }
    const uint8_t *raw =
        cached_effect_frame(group, frame, KI_EFFECT_WHOLE_GROUP_BYTES, read_effect_frame);
    if (raw) {
        return raw;
    }
    const uint8_t *group_data = load_effect_group(group);
    return group_data + frame_offset(group_data, frame, group->frames);
}

static const uint8_t *load_body_frame(unsigned player, const KiFighterGroup *group,
                                      unsigned frame) {
    if (!group->frames || group->frames > 512) {
        return load_group(player, group);
    }
    GroupSlot *s = group_lookup(player, group, false);
    if (s->full) {
        return s->data;
    }
    if (!s->header_ready) {
        unsigned header = 8 + group->frames * 4;
        assert(header <= group->bytes);
        group_read(player, s, 0, header);
        assert(le32(s->data + 4) <= group->bytes && le32(s->data + 4) >= header);
        s->header_ready = true;
    }
    if (!frame) {
        frame = 1;
    }
    if (frame > group->frames) {
        frame = group->frames;
    }
    unsigned bit = frame - 1;
    if (!(s->loaded[bit >> 5] & (1u << (bit & 31)))) {
        unsigned offset = frame_offset(s->data, frame, group->frames),
                 bytes = ki_fighter_frame_bytes(s->data, group->frames, offset);
        assert(offset >= 8u + group->frames * 4u && bytes >= 8);
        group_read(player, s, offset, bytes);
        s->loaded[bit >> 5] |= 1u << (bit & 31);
    }
    return s->data;
}

typedef struct {
    unsigned player;
    GroupSlot *slot;
} BodyWindowRead;

static bool read_body_window(void *context, unsigned source, unsigned target, unsigned bytes) {
    BodyWindowRead *reader = context;
    return group_read_to(reader->player, reader->slot, source, target, bytes);
}

static KiN64CinematicPose load_body_pose(unsigned player, const KiFighterGroup *group,
                                         unsigned frame, bool partial, bool projectile) {
    if (group->bytes > BODY_SLOT_BYTES) {
        GroupSlot *slot = group_lookup(player, group, projectile);
        BodyWindowRead reader = {player, slot};
        KiN64CinematicPose pose =
            ki_n64_cinematic_pose(&slot->window, slot->data, BODY_SLOT_BYTES, group->bytes,
                                  group->frames, frame, read_body_window, &reader);
        ki_assert(pose.pixels, "Oversized fighter frame unavailable");
        return pose;
    }
    const uint8_t *raw =
        partial ? load_body_frame(player, group, frame) : load_group(player, group);
    const unsigned offset = frame_offset(raw, frame, group->frames);
    return (KiN64CinematicPose){offset, ki_fighter_frame_bytes(raw, group->frames, offset),
                                raw + offset};
}
