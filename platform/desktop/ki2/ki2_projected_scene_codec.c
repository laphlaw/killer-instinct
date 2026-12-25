#include "ki2_projected_scene_codec.h"
#include "ki2_stages.h"
#include <string.h>

enum { HEADER = 32, OBJECT_WORDS = KI2_PROJECTED_OBJECTS * 9 };

typedef struct {
    uint8_t *out;
    const uint8_t *in;
    size_t at;
} Codec;

static uint32_t le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t x) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(x >> (i * 8));
    }
}

static uint32_t hash(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    while (n--) {
        h = (h ^ *p++) * 16777619u;
    }
    return h;
}

static uint32_t word(Codec *c, uint32_t n) {
    if (c->in) {
        n = le32(c->in + c->at);
    } else {
        put32(c->out + c->at, n);
    }
    c->at += 4;
    return n;
}

static uint16_t half(Codec *c, uint16_t n) {
    if (c->in) {
        n = (uint16_t)(c->in[c->at] | (unsigned)c->in[c->at + 1] << 8);
    } else {
        c->out[c->at] = (uint8_t)n;
        c->out[c->at + 1] = (uint8_t)(n >> 8);
    }
    c->at += 2;
    return n;
}

static uint8_t byte(Codec *c, uint8_t n) {
    if (c->in) {
        n = c->in[c->at];
    } else {
        c->out[c->at] = n;
    }
    ++c->at;
    return n;
}

static void signed_word(Codec *c, int32_t *p) {
    uint32_t bits;
    memcpy(&bits, p, 4);
    bits = word(c, bits);
    if (c->in) {
        memcpy(p, &bits, 4);
    }
}

static int asset_valid(const Ki2ProjectedAsset *a) {
    return a && a->bundle && a->bytes == 3808u * 512u && a->source_id >= KI2_STAGE_DUNGEON &&
           a->source_id <= KI2_STAGE_DOCK && a->object_count <= KI2_PROJECTED_OBJECTS;
}

static int scene_valid(const Ki2ProjectedScene *s, const Ki2ProjectedAsset *a) {
    return s && asset_valid(a) && s->initialized == 1 && s->rig.value[5] >= 0 &&
           s->rig.value[5] <= 83067 && s->actor_rig.value[5] >= 0 &&
           s->actor_rig.value[5] <= 83067 && s->camera.pitch == s->actor_rig.value[5] &&
           s->objects.count == a->object_count && s->bob_phase < 4096 &&
           s->backdrop.movie_phase < 80 && (s->flip == 0 || s->flip == 180) && s->heading >= 0 &&
           s->heading < 360 && s->rotation_mod >= 0 && s->rotation_mod <= 411774;
}

static size_t visit(Codec *c, Ki2ProjectedScene *s) {
    for (unsigned i = 0; i < 13; ++i) {
        signed_word(c, &s->rig.value[i]);
    }
    for (unsigned i = 0; i < 13; ++i) {
        signed_word(c, &s->actor_rig.value[i]);
    }
    signed_word(c, &s->camera.x);
    signed_word(c, &s->camera.y);
    signed_word(c, &s->camera.z);
    signed_word(c, &s->camera.sine);
    signed_word(c, &s->camera.cosine);
    signed_word(c, &s->camera.yaw);
    signed_word(c, &s->backdrop.scroll_counter);
    signed_word(c, &s->backdrop.target_x);
    signed_word(c, &s->backdrop.distance);
    s->backdrop.movie_phase = half(c, s->backdrop.movie_phase);
    for (unsigned i = 0; i < KI2_PROJECTED_OBJECTS; ++i) {
        for (unsigned j = 0; j < 9; ++j) {
            s->objects.value[i][j] = word(c, s->objects.value[i][j]);
        }
    }
    s->objects.random = word(c, s->objects.random);
    s->objects.count = word(c, s->objects.count);
    for (unsigned i = 0; i < 256; ++i) {
        s->objects.flags[i] = byte(c, s->objects.flags[i]);
    }
    for (unsigned i = 0; i < 3; ++i) {
        signed_word(c, &s->target[i]);
    }
    signed_word(c, &s->rotation);
    signed_word(c, &s->flip);
    signed_word(c, &s->heading);
    signed_word(c, &s->angular_velocity);
    signed_word(c, &s->rotation_mod);
    signed_word(c, &s->bob);
    s->bob_phase = half(c, s->bob_phase);
    s->entrance = byte(c, s->entrance);
    s->initialized = byte(c, s->initialized);
    return c->at;
}

size_t ki2_projected_scene_state_size(void) {
    return KI2_PROJECTED_SCENE_STATE_BYTES;
}

size_t ki2_projected_scene_save(const Ki2ProjectedScene *s, const Ki2ProjectedAsset *a, void *out,
                                size_t capacity) {
    _Static_assert(sizeof(int32_t) == 4 && sizeof(uint32_t) == 4,
                   "Codec requires32-bit integer fields");
    _Static_assert(KI2_PROJECTED_OBJECTS == 192, "Codec version owns192 object slots");
    _Static_assert(sizeof(((Ki2ProjectedScene *)0)->objects.value) == OBJECT_WORDS * 4,
                   "Codec version owns nine words per object");
    if (!scene_valid(s, a)) {
        return 0;
    }
    if (!out) {
        return KI2_PROJECTED_SCENE_STATE_BYTES;
    }
    if (capacity < KI2_PROJECTED_SCENE_STATE_BYTES) {
        return 0;
    }
    uint8_t *p = out;
    memset(p, 0, HEADER);
    memcpy(p, "K2PS", 4);
    put32(p + 4, (s->rig.value[5] || s->actor_rig.value[5]) ? 2 : 1);
    put32(p + 8, KI2_PROJECTED_SCENE_STATE_BYTES);
    put32(p + 12, a->source_id);
    put32(p + 16, a->object_count);
    /* Encoding visits only a local value; the caller's const state is never
     * written, including equal-value stores in the shared scalar visitor. */
    Ki2ProjectedScene copy = *s;
    Codec c = {.out = p, .at = HEADER};
    if (visit(&c, &copy) != KI2_PROJECTED_SCENE_STATE_BYTES) {
        return 0;
    }
    put32(p + 20, hash(p + HEADER, KI2_PROJECTED_SCENE_STATE_BYTES - HEADER));
    return KI2_PROJECTED_SCENE_STATE_BYTES;
}

int ki2_projected_scene_load(Ki2ProjectedScene *out, const Ki2ProjectedAsset *a, const void *data,
                             size_t bytes) {
    if (!out || !asset_valid(a) || !data || bytes != KI2_PROJECTED_SCENE_STATE_BYTES) {
        return 0;
    }
    const uint8_t *p = data;
    if (memcmp(p, "K2PS", 4) || (le32(p + 4) != 1 && le32(p + 4) != 2) || le32(p + 8) != bytes ||
        le32(p + 12) != a->source_id || le32(p + 16) != a->object_count || le32(p + 24) ||
        le32(p + 28) || le32(p + 20) != hash(p + HEADER, bytes - HEADER)) {
        return 0;
    }
    Ki2ProjectedScene next = {0};
    Codec c = {.in = p, .at = HEADER};
    if (visit(&c, &next) != bytes) {
        return 0;
    }
    next.camera.pitch = next.actor_rig.value[5];
    if (!scene_valid(&next, a)) {
        return 0;
    }
    if (next.rig.value[5] < 0 || next.rig.value[5] > 83067 || next.actor_rig.value[5] < 0 ||
        next.actor_rig.value[5] > 83067) {
        return 0;
    }
    if (le32(p + 4) == 1 && (next.rig.value[5] || next.actor_rig.value[5])) {
        return 0;
    }
    *out = next;
    return 1;
}
