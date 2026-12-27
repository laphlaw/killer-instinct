/* Copy-on-write leaderboard tables for the reproduction cartridge.
 *
 * Blocks 4..9 hold two 24-byte directories. Blocks 10..99 hold eighteen
 * interchangeable 40-byte pages. Fourteen are sufficient for a full set of
 * rankings. Even a win that shifts all ten scores needs at most four new
 * pages. Empty and factory tables use no pages. We always allocate from the
 * lowest free addresses, so a new cabinet starts in the tested short range.
 */
#include "records_split.h"
#include "records_compact.h"
#include <string.h>

enum {
    ROOT_FIRST = 4,
    ROOT_BLOCKS = 3,
    PAGE_FIRST = ROOT_FIRST + 2 * ROOT_BLOCKS,
    PAGE_BLOCKS = 5,
    PAGE_COUNT = 18,
    PAGE_BYTES = PAGE_BLOCKS * KI_SPLIT_BLOCK,
    COMBO_GROUPS = KI_RECORD_CHARACTERS,
    SPEED = COMBO_GROUPS,
    SCORES = SPEED + 1,
    GROUPS = SCORES + 2,
    EMPTY = 0xff,
    FACTORY = 0xfe,
    ROOT_BYTES = ROOT_BLOCKS * KI_SPLIT_BLOCK,
    MAP = 8,
    CLEARS = MAP + GROUPS,
    /* Store the current compact image and two directories in the existing
     * per-store buffer. No second 2 KiB EEPROM shadow is needed during play. */
    ACTIVE = KI_N64_COMPACT_SLOT_BYTES,
    PENDING = ACTIVE + ROOT_BYTES,
};

_Static_assert(PAGE_FIRST + PAGE_COUNT * PAGE_BLOCKS == (int)KI_SPLIT_SETTINGS, "Page extent");
_Static_assert(CLEARS + 2 == ROOT_BYTES && PAGE_COUNT >= GROUPS + 4, "Directory extent");
_Static_assert(PENDING + ROOT_BYTES <= (int)KI_N64_RECORDS_BUFFER_BYTES, "Store capacity");

static unsigned group_size(unsigned g) {
    return g < SPEED    ? KI_COMPACT_COMBO_BYTES
           : g == SPEED ? KI_COMPACT_SPEED_BYTES
                        : KI_COMPACT_SCORES_BYTES / 2;
}

static unsigned group_offset(unsigned g) {
    if (g < SPEED) {
        return KI_COMPACT_COMBO_START + g * KI_COMPACT_COMBO_BYTES;
    }
    return g == SPEED ? KI_COMPACT_SPEED_START
                      : KI_N64_COMPACT_HEADER_BYTES + (g - SCORES) * group_size(g);
}

static unsigned root_block(unsigned slot) {
    return ROOT_FIRST + slot * ROOT_BLOCKS;
}

static unsigned page_block(unsigned page) {
    return PAGE_FIRST + page * PAGE_BLOCKS;
}

/* Bind the directory to the logical K4 CRC. The map is part of the protected
 * input, so even a bad reference to an identical-looking page is detected. */
static void bind_map(uint8_t *header, const uint8_t *root) {
    uint32_t crc = ki_n64_compact_crc(root + MAP, ROOT_BYTES - MAP);
    for (unsigned i = 0; i < 4; ++i) {
        header[4 + i] ^= (uint8_t)(crc >> (24 - 8 * i));
    }
}

static bool factory_image(uint8_t *out) {
    KiRecords factory;
    ki_records_init(&factory);
    return ki_n64_compact_records_encode(out, &factory, 0);
}

static bool unpack(uint8_t *out, const uint8_t *root, const uint8_t *image) {
    if (memcmp(root, "S4", 2) || !factory_image(out)) {
        return false;
    }
    memcpy(out, root, MAP);
    out[0] = 'K';
    bind_map(out, root);
    memcpy(out + KI_COMPACT_CLEARS, root + CLEARS, 2);
    unsigned used = 0;
    for (unsigned g = 0; g < GROUPS; ++g) {
        uint8_t *dst = out + group_offset(g);
        unsigned page = root[MAP + g];
        if (page == EMPTY) {
            memset(dst, 0, group_size(g));
        } else if (page != FACTORY) {
            if (page >= PAGE_COUNT || (used & (1u << page))) {
                return false;
            }
            used |= 1u << page;
            memcpy(dst, image + page_block(page) * KI_SPLIT_BLOCK, group_size(g));
        }
    }
    return true;
}

KiN64RecordsSaveState ki_split_load(KiN64RecordsStore *s, KiRecords *records,
                                    const uint8_t *image) {
    uint8_t compact[KI_N64_COMPACT_SLOT_BYTES];
    bool damaged = false;
    for (int slot = 0; slot < 2; ++slot) {
        const uint8_t *root = image + root_block(slot) * KI_SPLIT_BLOCK;
        if (memcmp(root, "S4", 2)) {
            continue;
        }
        KiRecords decoded;
        uint16_t seq;
        if (!unpack(compact, root, image) ||
            !ki_n64_compact_records_decode(&decoded, &seq, compact)) {
            damaged = true;
            continue;
        }
        uint16_t advance = (uint16_t)(seq - s->sequence);
        if (s->slot < 0 || (advance && advance < 0x8000)) {
            s->slot = slot;
            s->sequence = seq;
            *records = decoded;
            memcpy(s->wire, compact, sizeof compact);
            memcpy(s->wire + ACTIVE, root, ROOT_BYTES);
        }
    }
    if (s->slot >= 0) {
        return KI_N64_RECORDS_READY;
    }
    memset(records, 0, sizeof *records);
    return damaged ? KI_N64_RECORDS_IO_ERROR : KI_N64_RECORDS_EMPTY;
}

/* Planning replaces the compact image before the header is published. Rebuild
 * the allocation map from verified media, without losing newer RAM scores. */
bool ki_split_recover(KiN64RecordsStore *s, KiRecords *records, const uint8_t *image) {
    KiN64RecordsStore disk = {.slot = -1, .pending_slot = -1};
    KiRecords saved;
    disk.state = ki_split_load(&disk, &saved, image);
    if (disk.state == KI_N64_RECORDS_IO_ERROR) {
        return false;
    }
    if (records->dirty) {
        if (disk.slot < 0) {
            if (s->slot >= 0) {
                return false;
            }
        } else {
            /* Only resume from our last good directory or the write whose
             * final verification failed. Never replace an unseen leaderboard. */
            const uint8_t *root = disk.wire + ACTIVE;
            bool previous = disk.slot == s->slot && !memcmp(root, s->wire + ACTIVE, ROOT_BYTES);
            bool published = disk.slot == s->pending_slot &&
                             !memcmp(root, s->wire + PENDING, ROOT_BYTES) &&
                             !memcmp(disk.wire, s->wire, KI_N64_COMPACT_SLOT_BYTES);
            if (!previous && !published) {
                return false;
            }
            if (published) {
                ki_split_accept(s, records);
                return true;
            }
        }
    } else {
        *records = saved;
    }
    *s = disk;
    return true;
}

static void emit(KiSplitWrites *writes, unsigned block, const uint8_t *data, unsigned bytes) {
    for (unsigned off = 0; off < bytes; off += KI_SPLIT_BLOCK) {
        writes->blocks[writes->count] = (uint8_t)block++;
        uint8_t *dst = writes->data + KI_SPLIT_BLOCK * writes->count++;
        const unsigned remaining = bytes - off;
        memset(dst, 0, KI_SPLIT_BLOCK);
        memcpy(dst, data + off, remaining < KI_SPLIT_BLOCK ? remaining : KI_SPLIT_BLOCK);
    }
}

_Static_assert(GROUPS *PAGE_BLOCKS + ROOT_BLOCKS <= KI_N64_RECORDS_BUFFER_BYTES / KI_SPLIT_BLOCK,
               "Write plan capacity");

bool ki_split_plan(KiN64RecordsStore *s, const KiRecords *r, KiSplitWrites *writes) {
    uint8_t next[KI_N64_COMPACT_SLOT_BYTES], factory[KI_N64_COMPACT_SLOT_BYTES];
    if (!ki_n64_compact_records_encode(next, r, (uint16_t)(s->sequence + 1)) ||
        !factory_image(factory)) {
        return false;
    }
    const uint8_t *active = s->wire + ACTIVE;
    unsigned used = 0;
    if (s->slot >= 0) {
        for (unsigned g = 0; g < GROUPS; ++g) {
            unsigned page = active[MAP + g];
            if (page < PAGE_COUNT) {
                used |= 1u << page;
            }
        }
    }
    writes->count = 0;
    uint8_t *root = s->wire + PENDING;
    memcpy(root, next, MAP);
    root[0] = 'S';
    memcpy(root + CLEARS, next + KI_COMPACT_CLEARS, 2);
    static const uint8_t empty[PAGE_BYTES];
    for (unsigned g = 0; g < GROUPS; ++g) {
        unsigned start = group_offset(g), size = group_size(g);
        const uint8_t *data = next + start;
        unsigned page;
        if (s->slot >= 0 && !memcmp(data, s->wire + start, size)) {
            page = active[MAP + g];
        } else if (!memcmp(data, empty, size)) {
            page = EMPTY;
        } else if (!memcmp(data, factory + start, size)) {
            page = FACTORY;
        } else {
            for (page = 0; page < PAGE_COUNT && (used & (1u << page)); ++page) {
            }
            if (page == PAGE_COUNT) {
                return false;
            }
            used |= 1u << page;
            emit(writes, page_block(page), data, size);
        }
        root[MAP + g] = (uint8_t)page;
    }
    bind_map(root, root);
    s->pending_slot = s->slot == 0 ? 1 : 0;
    unsigned base = root_block(s->pending_slot);
    emit(writes, base + 1, root + MAP, ROOT_BYTES - MAP);
    emit(writes, base, root, MAP);
    memcpy(s->wire, next, sizeof next);
    return true;
}

/* Validate the old root and its pages as well as all new and reused pages
 * before publishing. After publication also require the real header. */
bool ki_split_matches(const KiN64RecordsStore *s, const uint8_t *image, bool committing) {
    uint8_t compact[KI_N64_COMPACT_SLOT_BYTES];
    if (s->slot >= 0) {
        const uint8_t *prev = image + root_block(s->slot) * KI_SPLIT_BLOCK;
        KiRecords records;
        uint16_t seq;
        if (memcmp(prev, s->wire + ACTIVE, ROOT_BYTES) || !unpack(compact, prev, image) ||
            !ki_n64_compact_records_decode(&records, &seq, compact) || seq != s->sequence) {
            return false;
        }
    }
    const uint8_t *target = image + root_block(s->pending_slot) * KI_SPLIT_BLOCK;
    const uint8_t *pending = s->wire + PENDING;
    unsigned start = committing ? MAP : 0;
    return !memcmp(target + start, pending + start, ROOT_BYTES - start) &&
           unpack(compact, pending, image) && !memcmp(s->wire, compact, sizeof compact);
}

void ki_split_accept(KiN64RecordsStore *s, KiRecords *r) {
    memcpy(s->wire + ACTIVE, s->wire + PENDING, ROOT_BYTES);
    s->slot = s->pending_slot;
    s->pending_slot = -1;
    s->sequence = (uint16_t)(s->sequence + 1);
    s->state = KI_N64_RECORDS_READY;
    uint8_t compact[KI_N64_COMPACT_SLOT_BYTES];
    r->dirty = !ki_n64_compact_records_encode(compact, r, s->sequence) ||
               memcmp(compact, s->wire, sizeof compact);
}
