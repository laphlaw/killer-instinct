/* Loads projected stage geometry and projects it using the match camera. */
#include "projected_stage.h"
#include "core/stages.h"
#include <string.h>

#define SOURCE_BASE UINT32_C(0x88610000)
#define GRAPH_LIMIT 512

typedef struct {
    KiProjectedAsset *asset;
    uint32_t nodes[GRAPH_LIMIT], leaves[GRAPH_LIMIT], primitives[GRAPH_LIMIT];
    /* Transient offset -> encounter-order index. This does not reorder the
     * published asset or mutate the source bundle. Zero denotes an empty slot. */
    uint16_t index_slot[KI_PROJECTED_INDICES];
} Reader;

static int range(const KiProjectedAsset *a, uint32_t pointer, size_t bytes, size_t *offset) {
    if (pointer < SOURCE_BASE) {
        return 0;
    }
    size_t off = pointer - SOURCE_BASE;
    if (off > a->bytes || bytes > a->bytes - off) {
        return 0;
    }
    if (offset) {
        *offset = off;
    }
    return 1;
}

static int word(const KiProjectedAsset *a, uint32_t pointer, uint32_t *out) {
    size_t off;
    if (!range(a, pointer, 4, &off)) {
        return 0;
    }
    const uint8_t *p = a->bundle + off;
    *out = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    return 1;
}

/* 15C80 copies five boundaries, 18668 converts them to world units.
 * 148F0 skips the lower sentinel. Paint from both ends toward the
 * camera band. Equality enters the next band. */
int ki_projected_root_order(const KiProjectedAsset *a, float height, unsigned order[4]) {
    if (!a || !a->bundle || a->back_count != 4 || !order || !range(a, a->root[2], 20, NULL)) {
        return 0;
    }
    for (unsigned pivot = 0; pivot < 4; pivot++) {
        uint32_t limit;
        if (!word(a, a->root[2] + 4 * (pivot + 1), &limit)) {
            return 0;
        }
        if (height < (float)(int32_t)limit / 250.0f) {
            for (unsigned i = 0; i < 4; i++) {
                order[i] = i < pivot ? i : 3 - (i - pivot);
            }
            return 1;
        }
    }
    return 0;
}

static int remember(uint32_t *list, unsigned *count, uint32_t pointer) {
    for (unsigned i = 0; i < *count; ++i) {
        if (list[i] == pointer) {
            return 0;
        }
    }
    if (*count == GRAPH_LIMIT) {
        return -1;
    }
    list[(*count)++] = pointer;
    return 1;
}

static int index_field(Reader *r, uint32_t pointer) {
    KiProjectedAsset *a = r->asset;
    uint32_t value;
    if (!word(a, pointer, &value)) {
        return 0;
    }
    /* Source18488/184f4 preserves already-relocated negative words. Native
     * metadata normalizes valid projected-array pointers back to indices. */
    if (value & UINT32_C(0x80000000)) {
        if (value < a->root[11] || (value - a->root[11]) % 12) {
            return 0;
        }
        value = (value - a->root[11]) / 12;
    }
    if (value >= a->point_count) {
        return 0;
    }
    uint32_t offset = pointer - SOURCE_BASE;
    _Static_assert(KI_PROJECTED_INDICES == 2048, "Index table hash width");
    unsigned slot = (offset * UINT32_C(2654435761)) >> 21;
    for (unsigned probe = 0; probe < KI_PROJECTED_INDICES; ++probe) {
        unsigned entry = r->index_slot[slot];
        if (!entry) {
            break;
        }
        if (a->index[entry - 1].offset == offset) {
            return a->index[entry - 1].point == value;
        }
        slot = (slot + 1) & (KI_PROJECTED_INDICES - 1);
    }
    if (a->index_count == KI_PROJECTED_INDICES) {
        return 0;
    }
    r->index_slot[slot] = (uint16_t)(a->index_count + 1);
    a->index[a->index_count++] = (KiProjectedIndex){offset, value};
    return 1;
}

static int leaf(Reader *r, uint32_t pointer) {
    KiProjectedAsset *a = r->asset;
    uint32_t kind;
    if (!word(a, pointer + 4, &kind) || kind > 2) {
        return 0;
    }
    int added = remember(r->leaves, &a->leaf_count, pointer);
    if (added < 0) {
        return 0;
    }
    if (!added || kind == 2) {
        return 1;
    }
    if (!index_field(r, pointer + 8)) {
        return 0;
    }
    if (kind == 1) {
        return 1;
    }
    uint32_t groups;
    if (!word(a, pointer + 12, &groups) || !groups || groups > 1000 ||
        !range(a, pointer + 16, groups * 4, NULL)) {
        return 0;
    }
    for (unsigned i = 0; i < groups; ++i) {
        uint32_t group, count;
        if (!word(a, pointer + 16 + i * 4, &group) || !word(a, group + 16, &count)) {
            return 0;
        }
        if (count & UINT32_C(0x80000000)) {
            count = 0u - count;
        }
        if (!count || count > 1000 || !range(a, group + 20, count * 4, NULL)) {
            return 0;
        }
        for (unsigned j = 0; j < count; ++j) {
            uint32_t primitive, type;
            if (!word(a, group + 20 + j * 4, &primitive) || !word(a, primitive, &type) ||
                type > 2) {
                return 0;
            }
            added = remember(r->primitives, &a->primitive_count, primitive);
            if (added < 0) {
                return 0;
            }
            if (!added) {
                continue;
            }
            unsigned start = type == 0 ? 16 : 12;
            for (unsigned k = 0; k < 4; ++k) {
                if (!index_field(r, primitive + start + k * 4)) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

static int node(Reader *r, uint32_t pointer, unsigned depth) {
    KiProjectedAsset *a = r->asset;
    uint32_t kind;
    if (depth >= 128 || !word(a, pointer, &kind) || kind > 2) {
        return 0;
    }
    /* Original trees have distinct branch nodes. Reject cycles/shared branch
     * graphs instead of permitting an unbounded recursive source walk. */
    if (remember(r->nodes, &a->node_count, pointer) != 1) {
        return 0;
    }
    if (kind == 1) {
        return leaf(r, pointer);
    }
    if (kind == 2) {
        uint32_t count;
        if (!word(a, pointer + 4, &count) || !count || count > 1000 ||
            !range(a, pointer + 8, count * 4, NULL)) {
            return 0;
        }
        for (unsigned i = 0; i < count; ++i) {
            uint32_t child;
            if (!word(a, pointer + 8 + i * 4, &child) || !leaf(r, child)) {
                return 0;
            }
        }
    } else {
        for (unsigned i = 0; i < 2; ++i) {
            uint32_t child;
            if (!word(a, pointer + 16 + i * 4, &child) || !node(r, child, depth + 1)) {
                return 0;
            }
        }
    }
    return 1;
}

int ki_projected_asset_open(KiProjectedAsset *a, const uint8_t *data, size_t bytes,
                            unsigned stage) {
    if (!a || !data || stage < KI1_STAGE_CASTLE_ROOFTOP || stage > KI1_STAGE_SKY_PLATFORM ||
        bytes < 88 || bytes > UINT32_MAX - SOURCE_BASE) {
        return 0;
    }
    memset(a, 0, sizeof *a);
    a->bundle = data;
    a->bytes = bytes;
    a->original_stage = stage;
    uint32_t root;
    if (!word(a, SOURCE_BASE, &root) || root != SOURCE_BASE + 16) {
        return 0;
    }
    for (unsigned i = 0; i < 18; ++i) {
        if (!word(a, root + i * 4, &a->root[i])) {
            return 0;
        }
    }
    const unsigned fields[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 16};
    for (unsigned i = 0; i < sizeof fields / sizeof *fields; ++i) {
        if (!range(a, a->root[fields[i]], 4, NULL)) {
            return 0;
        }
    }
    uint32_t back, front, points;
    if (!word(a, a->root[0], &back) || !word(a, a->root[3], &front) ||
        !word(a, a->root[7], &points)) {
        return 0;
    }
    if (back != 4 || front != 0 || !points || points > KI_PROJECTED_POINTS) {
        return 0;
    }
    a->back_count = back;
    a->front_count = front;
    a->point_count = points;
    if (!range(a, a->root[1], back * 4, NULL) || !range(a, a->root[2], (back + 1) * 4, NULL) ||
        !range(a, a->root[8], points * 12, NULL) || !range(a, a->root[11], points * 12, NULL)) {
        return 0;
    }
    Reader reader = {.asset = a};
    for (unsigned i = 0; i < back; ++i) {
        uint32_t pointer;
        if (!word(a, a->root[1] + i * 4, &pointer) || !node(&reader, pointer, 0)) {
            return 0;
        }
    }
    return 1;
}

void ki_projected_scene_init(KiProjectedScene *s, const KiProjectedAsset *a) {
    assert(s && a && a->bundle && a->point_count > 0 && a->point_count <= KI_PROJECTED_POINTS);
    memset(s, 0, sizeof *s);
    s->point_count = a->point_count;
    for (unsigned i = 0; i < s->point_count; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            uint32_t world, projected;
            int ok = word(a, a->root[8] + i * 12 + j * 4, &world) &&
                     word(a, a->root[11] + i * 12 + j * 4, &projected);
            assert(ok);
            memcpy(&s->world[i][j], &world, 4);
            memcpy(&s->projected[i][j], &projected, 4);
        }
    }
}

void ki_projected_scene_project(KiProjectedScene *s, const KiLayeredCamera *c) {
    assert(s && c && s->point_count > 0 && s->point_count <= KI_PROJECTED_POINTS);
    ki_layered_project_count(c, s->world, s->projected, s->point_count);
}

int ki_projected_scene6_boot(KiProjectedScene6 *out, const KiProjectedAsset *a) {
    if (!out || !a || !a->bundle || a->original_stage != KI1_STAGE_CASTLE_ROOFTOP ||
        a->point_count != KI_CASTLE_ROOFTOP_STATIC_POINTS || a->root[14] != 1 || a->root[17] != 1 ||
        !range(a, a->root[8], KI_CASTLE_ROOFTOP_POINTS * 12, NULL) ||
        !range(a, a->root[11], KI_CASTLE_ROOFTOP_POINTS * 12, NULL)) {
        return 0;
    }
    KiProjectedScene6 s = {0};
    uint32_t value, table, count, pointer, root;
    /* The nineteenth header field owns eight world objects; header13 instead
     * counts the three screen backgrounds. Do not infer world count from it. */
    if (!word(a, SOURCE_BASE + 0x58, &table) || !word(a, table, &count) || count != 8 ||
        !word(a, a->root[13], &count) || count != 3 || !word(a, a->root[16], &count) ||
        count != 1 || !word(a, a->root[16] + 4, &pointer)) {
        return 0;
    }
    static const int32_t screen[15] = {180, 35, 286, 2, 3, 3, 0, 0, 250, 0, 2, 13, 2, 2, 7};
    for (unsigned j = 0; j < 15; ++j) {
        if (!word(a, pointer + j * 4, &value) || value != (uint32_t)screen[j]) {
            return 0;
        }
    }
    /* Source mixed root3 contains ordinary leaves, sprites and the actor leaf.
     * Carry native slot indices instead of retaining addresses in owned state. */
    static const unsigned kind[9] = {0, 1, 0, 1, 0, 1, 0, 1, 2};
    static const unsigned anchor[8] = {216, 442, 218, 443, 344, 444, 342, 445};
    if (!word(a, a->root[1] + 12, &root) || !word(a, root, &value) || value != 2 ||
        !word(a, root + 4, &count) || count != 9) {
        return 0;
    }
    for (unsigned i = 0; i < 9; ++i) {
        if (!word(a, root + 8 + i * 4, &pointer) || !word(a, pointer, &value) || value != 1 ||
            !word(a, pointer + 4, &value) || value != kind[i]) {
            return 0;
        }
        if (i < 8) {
            if (!word(a, pointer + 8, &value)) {
                return 0;
            }
            if (value & UINT32_C(0x80000000)) {
                if (value < a->root[11] || (value - a->root[11]) % 12) {
                    return 0;
                }
                value = (value - a->root[11]) / 12;
            }
            if (value != anchor[i]) {
                return 0;
            }
        }
        s.order[i] = i;
    }
    for (unsigned i = 0; i < KI_CASTLE_ROOFTOP_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            if (!word(a, a->root[8] + i * 12 + j * 4, &value)) {
                return 0;
            }
            memcpy(&s.world[i][j], &value, 4);
            if (!word(a, a->root[11] + i * 12 + j * 4, &value)) {
                return 0;
            }
            memcpy(&s.projected[i][j], &value, 4);
        }
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (!word(a, table + 4 + i * 4, &pointer)) {
            return 0;
        }
        for (unsigned j = 0; j < 12; ++j) {
            if (!word(a, pointer + j * 4, &value)) {
                return 0;
            }
            memcpy(&s.objects.object[i].value[j], &value, 4);
        }
        const int32_t *r = s.objects.object[i].value;
        /* Immutable source clocks/height/index only: settled RAM is not a
         * constructor. Source reset itself preserves elapsed and other words. */
        if (r[1] || r[3] || r[4] != (int32_t)i * 4 || r[5] || r[8] || r[11] != 2) {
            return 0;
        }
    }
    if (!word(a, a->root[6], &value) || value != 917504) {
        return 0;
    }
    ki_projected_world6_reset(&s.objects, KI_CASTLE_ROOFTOP_STATIC_POINTS, (int32_t)value);
    ki_projected_screen6_init(&s.screen);
    s.initialized = 1;
    if (!ki_projected_scene6_valid(&s, 0)) {
        return 0;
    }
    *out = s;
    return 1;
}

int ki_projected_scene8_boot(KiProjectedScene8 *out, const KiProjectedAsset *a) {
    if (!out || !a || !a->bundle || a->original_stage != KI1_STAGE_DESERT_ROOFTOP ||
        a->point_count != KI_DESERT_ROOFTOP_STATIC_POINTS || a->root[14] != 2 ||
        !range(a, a->root[8], KI_DESERT_ROOFTOP_POINTS * 12, NULL) ||
        !range(a, a->root[11], KI_DESERT_ROOFTOP_POINTS * 12, NULL)) {
        return 0;
    }
    KiProjectedScene8 s = {0};
    uint32_t value, root, count, pointer;
    if (!word(a, SOURCE_BASE + 0x118, &count) || count != 4 || !word(a, a->root[16], &count) ||
        count != 3 || !word(a, a->root[1], &root) || !word(a, root, &value) || value != 2 ||
        !word(a, root + 4, &count) || count != 8) {
        return 0;
    }
    for (unsigned i = 0; i < 8; ++i) {
        uint32_t anchor;
        if (!word(a, root + 8 + i * 4, &pointer) || !word(a, pointer, &value) || value != 1 ||
            !word(a, pointer + 4, &value) || value != 0 || !word(a, pointer + 8, &anchor)) {
            return 0;
        }
        if (anchor & UINT32_C(0x80000000)) {
            if (anchor < a->root[11] || (anchor - a->root[11]) % 12) {
                return 0;
            }
            anchor = (anchor - a->root[11]) / 12;
        }
        if (anchor != ki_projected_scene8_anchor(i)) {
            return 0;
        }
        s.order[i] = i;
    }
    for (unsigned i = 0; i < KI_DESERT_ROOFTOP_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            if (!word(a, a->root[8] + i * 12 + j * 4, &value)) {
                return 0;
            }
            memcpy(&s.world[i][j], &value, 4);
            if (!isfinite(s.world[i][j]) || fabsf(s.world[i][j]) > 1024.0f) {
                return 0;
            }
            if (!word(a, a->root[11] + i * 12 + j * 4, &value)) {
                return 0;
            }
            memcpy(&s.projected[i][j], &value, 4);
        }
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (!word(a, SOURCE_BASE + 0x11c + i * 4, &pointer)) {
            return 0;
        }
        for (unsigned j = 0; j < 18; ++j) {
            if (!word(a, pointer + j * 4, &value)) {
                return 0;
            }
            memcpy(&s.objects.object[i].value[j], &value, 4);
        }
        /* This constructor is for immutable descriptors, not settled RAM. */
        const int32_t *r = s.objects.object[i].value;
        if (r[1] || r[3] || r[5] < 0 || r[5] >= 256 || r[8] < 0 || r[8] >= 256 || r[11] != 1 ||
            r[14]) {
            return 0;
        }
    }
    ki_projected_scene8_objects_reset(&s);
    ki_projected_screen8_init(&s.screen);
    s.initialized = 1;
    if (!ki_projected_scene8_valid(&s, 0)) {
        return 0;
    }
    *out = s;
    return 1;
}

int ki_projected_scene7_boot(KiProjectedScene7 *out, const KiProjectedAsset *a) {
    if (!out || !a || !a->bundle || a->original_stage != KI1_STAGE_CHICAGO_ROOFTOP ||
        a->point_count != KI_CHICAGO_ROOFTOP_POINTS || a->root[14] != 0) {
        return 0;
    }
    KiProjectedScene7 s = {0};
    uint32_t value;
    for (unsigned i = 0; i < KI_CHICAGO_ROOFTOP_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            if (!word(a, a->root[8] + i * 12 + j * 4, &value)) {
                return 0;
            }
            memcpy(&s.world[i][j], &value, 4);
            if (!word(a, a->root[11] + i * 12 + j * 4, &value)) {
                return 0;
            }
            memcpy(&s.projected[i][j], &value, 4);
        }
    }
    /* Reject changed immutable descriptor clocks/positions before reset. */
    uint32_t count, pointer;
    static const int32_t x[8] = {360, 380, 67, 770, 790, 480, 360, 680};
    if (!word(a, a->root[16], &count) || count != 8) {
        return 0;
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (!word(a, a->root[16] + 4 + i * 4, &pointer) || !word(a, pointer, &value) ||
            value != (uint32_t)x[i]) {
            return 0;
        }
        for (unsigned j = 0; j < 4; ++j) {
            static const unsigned offset[4] = {24, 28, 32, 36};
            if (!word(a, pointer + offset[j], &value) || value) {
                return 0;
            }
        }
    }
    ki_projected_screen7_init(&s.screen);
    s.initialized = 1;
    if (!ki_projected_scene7_valid(&s, 0)) {
        return 0;
    }
    *out = s;
    return 1;
}
