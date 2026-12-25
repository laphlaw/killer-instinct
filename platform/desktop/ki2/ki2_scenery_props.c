#include "ki2_scenery_props.h"
#include "ki2_scenery_debris.h"
#include "ki2_scenery_weather.h"
#include "ki2_stages.h"
#define KI_FX_BGR_SURFACE 1
#undef KI_PRESENTATION_ROW_CLIP
#define KI_PRESENTATION_ROW_CLIP 0
#define KI_FX_LINEAR_WRAP_RIGHT 312
#include "core/effects/hit_effects_render.h"
#include <limits.h>
#include <string.h>

static uint32_t word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t signed_word(uint32_t u) {
    int32_t n;
    memcpy(&n, &u, 4);
    return n;
}

static int32_t integer(const uint8_t *p) {
    return signed_word(word(p));
}

static int half(const uint8_t *p) {
    unsigned u = ki_fx_le16(p);
    return u < 32768 ? (int)u : (int)u - 65536;
}

static void putword(uint8_t *p, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(n >> (i * 8));
    }
}

static void puthalf(uint8_t *p, int n) {
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)((unsigned)n >> 8);
}

static int32_t add(int32_t a, int32_t b) {
    return signed_word((uint32_t)a + (uint32_t)b);
}

static int32_t sub(int32_t a, int32_t b) {
    return signed_word((uint32_t)a - (uint32_t)b);
}

static int byte(int x) {
    x &= 255;
    return x < 128 ? x : x - 256;
}

void ki2_scenery_flat_camera_x(int32_t fighter0, int32_t fighter1, int16_t lower, uint16_t upper,
                               int32_t pan, int32_t *camera, int32_t *target, int32_t *velocity) {
    int32_t mean = add(fighter0, fighter1) >> 1;
    if ((mean >> 8) < lower) {
        mean = (int32_t)lower * 256;
    }
    if ((mean >> 8) >= upper) {
        mean = (int32_t)upper * 256;
    }
    int32_t step = sub(mean, *camera) >> 3;
    if (step > 1024) {
        step = 1024;
    }
    if (step < -1024) {
        step = -1024;
    }
    *target = mean;
    *velocity = step;
    *camera = sub(add(*camera, step), pan);
}

static const uint8_t *source(const Ki2StageAsset *a, uint32_t address, size_t bytes) {
    if (!a || !a->data || address < a->address ||
        (uint64_t)address - a->address + bytes > a->bytes) {
        return NULL;
    }
    return a->data + (address - a->address);
}

int ki2_scenery_flat_camera_profile(const Ki2SceneryPropAsset *a, unsigned slot,
                                    Ki2FlatCameraProfile *out) {
    static const uint16_t upper[16] = {507, 520, 0, 820, 820, 0, 0, 0,
                                       0,   0,   0, 796, 484, 0, 0, 800};
    if (!a || !out || slot >= 16 || !upper[slot]) {
        return 0;
    }
    const uint8_t *entry = source(&a->constructors, 0x88016fb8 + slot * 4, 4);
    if (!entry) {
        return 0;
    }
    const uint8_t *records = source(&a->constructors, word(entry) + 8, 40);
    if (!records) {
        return 0;
    }
    *out = (Ki2FlatCameraProfile){add(integer(records + 4), integer(records + 24)) >> 1,
                                  slot == KI2_STAGE_MUSEUM ? 260 : 0, upper[slot]};
    return 1;
}

int ki2_scenery_prop_asset_open(Ki2SceneryPropAsset *out, const uint8_t *b, size_t n) {
    if (!out || !b || n != KI2_SCENERY_PROP_ASSET_BYTES || memcmp(b, "K2SP", 4) ||
        word(b + 4) != 1 || word(b + 8) != n || word(b + 12) != 1820 || word(b + 16) != 9216 ||
        word(b + 20) != 128 || word(b + 24) || word(b + 28)) {
        return 0;
    }
    Ki2SceneryPropAsset a = {{b + 32, 1820, 0x88016fb8, {0}},
                             {b + 32 + 1820, 9216, 0x8805e410, {0}},
                             b + 32 + 1820 + 9216,
                             b + 32 + 1820 + 9216 + 16,
                             {0}};
    *out = a;
    return 1;
}

int ki2_scenery_props_reset(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned slot) {
    if (!s || !a || slot > 15) {
        return 0;
    }
    unsigned runtime =
        slot >= KI2_STAGE_DUNGEON && slot <= KI2_STAGE_DOCK ? KI2_STAGE_DUNGEON : slot;
    const uint8_t *table = source(&a->constructors, 0x88016fb8 + runtime * 4, 4);
    if (!table) {
        return 0;
    }
    uint32_t root = word(table);
    const uint8_t *header = source(&a->constructors, root, 8);
    if (!header) {
        return 0;
    }
    unsigned count = word(header + 4);
    if (count < 2 || count > 40) {
        return 0;
    }
    Ki2SceneryProps next = {.count = count, .slot = slot};
    for (unsigned i = 0; i < 40; ++i) {
        next.order[i] = (uint8_t)i;
    }
    for (unsigned i = 2; i < count; ++i) {
        const uint8_t *r = source(&a->constructors, root + 8 + i * 20, 20);
        if (!r) {
            return 0;
        }
        uint8_t *p = next.actor[i];
        p[0] = r[0] & 127;
        p[1] = r[0] & 128;
        p[0x8c] = r[1];
        p[0x55] = 16;
        p[0x54] = r[2];
        p[0x56] = r[3];
        puthalf(p + 0x58, r[17] << 8);
        puthalf(p + 0x5a, r[17] << 8);
        puthalf(p + 0xe0, ki_fx_le16(r + 18));
        p[0x94] = r[16] & 240;
        if (r[16] & 4) {
            p[0x61] = 40;
        }
        p[0x95] = (r[16] >> 1) & 1;
        p[0x24] = (uint8_t)(r[16] & 1 ? -2 : 2);
        putword(p + 0x3c, 96);
        putword(p + 4, word(r + 4));
        putword(p + 0x68, word(r + 4));
        putword(p + 8, word(r + 8) & 0xffffff00u);
        p[0xac] = word(r + 8) & 31;
        putword(p + 12, word(r + 12));
        putword(p + 0x40, 0x01000100);
        putword(p + 0x4c, 0x01000100);
    }
    *s = next;
    return 1;
}

unsigned ki2_scenery_prop_sway(uint8_t p[256], int force, int acceleration) {
    unsigned angle = ki_fx_le16(p + 0xda);
    int velocity = half(p + 0x38), delta = 2048 - (int)angle;
    puthalf(p + 0x34, p[0x56]);
    if (delta <= 0) {
        if (delta >= -15 && velocity >= 0 && velocity < 32) {
            force = acceleration = velocity = 0;
        }
        force = -force;
        acceleration = -acceleration;
    }
    if ((velocity ^ force) >= 0) {
        force = acceleration;
    }
    velocity = add(velocity, force);
    puthalf(p + 0x38, velocity);
    int32_t next = add((int32_t)angle, velocity >> 1);
    if (next < 0) {
        next = 0;
        putword(p + 0x38, 0);
    }
    if (next >= 4096) {
        next = 4096;
        putword(p + 0x38, 0);
    }
    puthalf(p + 0xda, next);
    return (unsigned)next;
}

int ki2_scenery_ship_bob_value(uint32_t phase) {
    static const int8_t bob[24] = {0, -1, -2, -3, -3, -4, -4, -4, -3, -3, -2, -1,
                                   0, 1,  2,  3,  3,  4,  4,  4,  3,  3,  2,  1};
    return phase < 144 ? bob[phase / 6] : 0;
}

int ki2_scenery_ship_bob(uint32_t *phase) {
    if (!phase || *phase >= 144) {
        return 0;
    }
    *phase = (*phase + 1) % 144;
    return ki2_scenery_ship_bob_value(*phase);
}

int ki2_scenery_prop_contact(uint8_t p[256], const Ki2SceneryContact *c, uint32_t box,
                             unsigned flags, int32_t reach) {
    if (!p || !c || !c->fighter[0] || !c->fighter[1] || c->collision_disabled) {
        return -1;
    }
    int32_t center = flags & 2 ? integer(p + 0x68) >> 8 : integer(p + 4);
    int32_t left = sub(center, byte(box) * 256), right = add(left, (int)((box >> 8) & 255) * 256);
    int32_t bottom = sub(integer(p + 12), (int)(int16_t)(box >> 8)),
            top = add(bottom, (int)(box >> 16));
    unsigned cooldown = p[0x45];
    if (cooldown) {
        p[0x45] = (uint8_t)--cooldown;
    }
    static const int8_t bounds[3][4] = {{32, 64, 8, 100}, {32, 64, 8, 116}, {32, 64, 8, 96}};
    for (unsigned i = 0; i < 2; ++i) {
        if (cooldown && i == p[0x44]) {
            continue;
        }
        const uint8_t *f = c->fighter[i];
        unsigned index = 0;
        if ((flags & 4) && c->attack_life[i]) {
        } else {
            if (flags & 4) {
                flags &= ~1u;
            }
            if (!(flags & 1)) {
                if (flags & 16) {
                    int speed = half(f + 0x84);
                    if (speed < 0) {
                        speed = -speed;
                    }
                    if (speed < 1024) {
                        continue;
                    }
                } else if (!(flags & 256)) {
                    if (integer(p + 12) < 6144 && integer(f + 16) >= -832) {
                        continue;
                    }
                    if (!integer(f + 0x98)) {
                        continue;
                    }
                }
                index = c->attack_class[i];
                if (!index) {
                    continue;
                }
            }
        }
        if (index >= 3) {
            continue;
        }
        int32_t x = flags & 2 ? integer(f + 0x68) >> 8 : integer(f + 4);
        int facing = byte(f[0x24]);
        if (flags & 128) {
            int32_t dx = sub(x, center);
            if ((dx >= reach || dx < -reach) && ((facing ^ dx) >= 0)) {
                continue;
            }
        }
        int32_t start = add(x, (facing > 0 ? -1 : 1) * bounds[index][0] * 256),
                end = add(start, (facing > 0 ? 1 : -1) * bounds[index][1] * 256);
        if (facing > 0 ? (start >= right || end <= left) : (start <= left || end >= right)) {
            continue;
        }
        int32_t y = sub(integer(f + 12), bounds[index][2] * 256);
        if (y >= top || add(y, bounds[index][3] * 256) <= bottom) {
            continue;
        }
        p[0x44] = (uint8_t)i;
        p[0x45] = 40;
        return (int)i;
    }
    return -1;
}

int ki2_scenery_prop_sequence_init(uint8_t p[256], const Ki2SceneryPropAsset *a,
                                   unsigned sequence) {
    if (sequence > 255) {
        return 0;
    }
    const uint8_t *r = source(&a->scripts, 0x8805e410 + sequence * 8, 8);
    if (!r) {
        return 0;
    }
    puthalf(p + 0x8a, r[7]);
    putword(p + 0x20, word(r));
    p[0x1c] = r[4];
    puthalf(p + 0x34, r[4]);
    putword(p + 0x18, 0);
    putword(p + 0x14, 0);
    puthalf(p + 0x2c, r[6]);
    return 1;
}

int ki2_scenery_prop_script_info(const Ki2SceneryPropAsset *a, unsigned sequence, uint32_t wanted,
                                 uint8_t writable[256], unsigned *max_frame) {
    if (!a || !writable || !max_frame || sequence > 255) {
        return 0;
    }
    memset(writable, 0, 256);
    *max_frame = 0;
    const uint8_t *entry = source(&a->scripts, 0x8805e410 + sequence * 8, 8);
    if (!entry) {
        return 0;
    }
    uint32_t pc = word(entry), seen[512];
    unsigned used = 0, found = 0;
    for (unsigned guard = 0; guard < 512; ++guard) {
        for (unsigned i = 0; i < used; ++i) {
            if (seen[i] == pc) {
                return found && *max_frame;
            }
        }
        seen[used++] = pc;
        const uint8_t *r = source(&a->scripts, pc, 2);
        if (!r) {
            return 0;
        }
        if (r[0]) {
            if (r[0] > *max_frame) {
                *max_frame = r[0];
            }
            pc += 2;
            if (pc == wanted) {
                found = 1;
            }
            continue;
        }
        unsigned op = r[1];
        if (op == 20) {
            return (found || !wanted) && *max_frame;
        }
        r = source(&a->scripts, pc, 4);
        if (!r) {
            return 0;
        }
        if (op == 7) {
            uint32_t target = ((pc + 8) & ~3u) - 4;
            const uint8_t *q = source(&a->scripts, target, 4);
            if (!q) {
                return 0;
            }
            pc = word(q);
        } else if (op == 18) {
            writable[r[2]] = 1;
            pc += 4;
        } else if (op == 16) {
            pc += 4;
        } else if (op == 1) {
            if (r[2] >= 255) {
                return 0;
            }
            writable[r[2]] = writable[r[2] + 1] = 1;
            pc += 4;
        } else {
            return 0;
        }
    }
    return 0;
}

static int order_move(Ki2SceneryProps *, unsigned);

static int sequence_step(Ki2SceneryProps *s, unsigned index, const Ki2SceneryPropAsset *a) {
    uint8_t *p = s->actor[index];
    uint32_t pc = word(p + 0x20);
    int32_t timer = integer(p + 0x18);
    if (!pc) {
        return 0;
    }
    if (timer >= 256) {
        putword(p + 0x18, (uint32_t)sub(timer, 256));
        return 1;
    }
    for (unsigned guard = 0; guard < 256; ++guard) {
        const uint8_t *r = source(&a->scripts, pc, 2);
        if (!r) {
            return 0;
        }
        if (r[0]) {
            int rate = half(p + 0x42);
            if (rate <= 0) {
                return 0;
            }
            int duration = (r[1] << 16) / rate;
            p[0x14] = r[0];
            pc += 2;
            putword(p + 0x20, pc);
            timer = add(p[0x18], duration);
            timer = sub(timer, 256);
            putword(p + 0x18, (uint32_t)timer);
            if (timer >= 0) {
                return 1;
            }
            continue;
        }
        unsigned op = r[1];
        r = source(&a->scripts, pc, 4);
        if (!r) {
            return 0;
        }
        if (op == 7) {
            uint32_t target = ((pc + 8) & ~3u) - 4;
            const uint8_t *q = source(&a->scripts, target, 4);
            if (!q) {
                return 0;
            }
            pc = word(q);
        } else if (op == 18) {
            p[r[2]] = r[3];
            pc += 4;
        } else if (op == 1) {
            if (r[2] >= 255) {
                return 0;
            }
            puthalf(p + r[2], r[3]);
            pc += 4;
        } else if (op == 16) {
            unsigned rank = r[2];
            if (rank) {
                uint8_t old = p[0x54];
                p[0x54] = (uint8_t)rank;
                int ok = order_move(s, index);
                p[0x54] = old;
                if (!ok) {
                    return 0;
                }
            }
            pc += 4;
        } else if (op == 20) {
            putword(p + 0x20, 0);
            return 1;
        } else {
            return 0;
        }
    }
    return 0;
}

static int order_move(Ki2SceneryProps *s, unsigned index) {
    unsigned rank = s->actor[index][0x54];
    if (!rank || rank > 40) {
        return 0;
    }
    unsigned at = 0;
    while (at < 40 && s->order[at] != index) {
        ++at;
    }
    if (at == 40) {
        return 0;
    }
    if (at == rank - 1) {
        return 1;
    }
    uint8_t order[40];
    unsigned dest = 0;
    for (unsigned i = 0; i < 40; ++i) {
        if (dest == rank - 1) {
            order[dest++] = (uint8_t)index;
        }
        if (s->order[i] != index) {
            order[dest++] = s->order[i];
        }
    }
    if (dest < 40) {
        order[dest++] = (uint8_t)index;
    }
    if (dest != 40) {
        return 0;
    }
    memcpy(s->order, order, 40);
    return 1;
}

static void prop_sound(const Ki2SceneryContact *c, unsigned selector) {
    if (c->sound && selector) {
        c->sound(c->sound_context, selector);
    }
}

/* Returns-1 to continue the original ambient0895c branch,1 when handled,0 for
 * an unrepresented input. Sound publication is separate from this actor owner. */
static int destruction_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                            const Ki2SceneryContact *c) {
    if (!c->destruction || !c->debris || !c->random ||
        (s->slot != KI2_STAGE_CASTLE && s->slot != KI2_STAGE_MUSEUM)) {
        return 0;
    }
    uint8_t *p = s->actor[i];
    Ki2SceneryDestruction *f = c->destruction;
    unsigned timer = p[0x48];
    if (!timer) {
        unsigned trigger = f->trigger & 255;
        if (trigger && (f->trigger >> 8) == 1) {
            if (trigger >= 4) {
                return -1;
            }
        } else {
            if (ki2_scenery_prop_contact(p, c, 0x50184020, 0x10, 0) < 0) {
                return -1;
            }
            prop_sound(c, p[0xac]);
        }
        if (s->slot == KI2_STAGE_MUSEUM) {
            f->left_limit = 0;
            f->trigger = 0x11c;
            putword(p + 0x58, 0x10001);
            p[0x48] = 33;
            timer = 33;
        } else {
            f->broken = 1;
            f->right_limit = 700;
            static const int32_t elevation[4] = {0x1000, 0x1000, 0x2800, 0x4000},
                                 angle[4] = {-32, 208, 0, 96};
            for (unsigned j = 0; j < 4; ++j) {
                if (!ki2_scenery_debris_spawn(s, a, c->debris, i, 0x88007e28, 3, elevation[j],
                                              angle[j], f->rate, c->random, c->random_context)) {
                    return 0;
                }
            }
            f->trigger = 0x11c;
            memset(p, 0, 256);
            return 1;
        }
    }
    timer = (timer - 1) & 255;
    p[0x48] = (uint8_t)timer;
    if (timer & 7) {
        return 1;
    }
    uint32_t r = c->random(c->random_context);
    putword(p + 4, (uint32_t)add(integer(p + 4), ((int)(r & 63) - 32) * 256));
    (void)c->random(c->random_context); /* Original calculates but never stores depth jitter. */
    r = c->random(c->random_context);
    putword(p + 12, (uint32_t)add(integer(p + 12), (int)(r & 15) * 256));
    if (!ki2_scenery_debris_spawn(s, a, c->debris, i, 0x88007e40, 1, 0x1000, -32, f->rate,
                                  c->random, c->random_context)) {
        return 0;
    }
    if (!timer) {
        memset(p, 0, 256);
    }
    return 1;
}

int ki2_scenery_glow_spawn(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned parent,
                           uint32_t rate) {
    if (!s || !a || parent < 2 || parent >= 40 || s->actor[parent][0] != 0x26) {
        return 0;
    }
    uint8_t scratch[KI2_SCENERY_ACTOR_BYTES];
    uint8_t *n = ki2_scenery_birth_record(s, scratch);
    memset(n, 0, 256);
    n[0] = n[1] = 0x27;
    memcpy(n + 4, s->actor[parent] + 4, 12);
    n[0x94] = 96;
    n[0x8e] = 6;
    n[0x54] = 25;
    n[0x55] = 16;
    n[0x24] = 2;
    putword(n + 0x40, rate);
    putword(n + 0x4c, rate);
    return ki2_scenery_prop_sequence_init(n, a, 76);
}

/* Sequence work precedes these source078b4/07950 branches. Spaceship suppresses
 * the neighboring stages' horizontal kick owner but retains its E4/E7 stores. */
static int spaceship_impact_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                                 const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    Ki2ScenerySpaceship *f = c->spaceship;
    if (p[0x56] == 74 && f->broken) {
        putword(p + 0x3c, 40);
        ki2_scenery_debris_vertical(p);
        if (byte(p[14]) + 1 < 0) {
            memset(p, 0, 256);
            return 1;
        }
    }
    if (p[0xe0]) {
        if (i != 4 || p[0x56] != 70 || p[0xe0] != 7) {
            return 0;
        }
        int contact = ki2_scenery_prop_contact(p, c, 0x50184020, p[0xe0], p[0x14]);
        if (contact >= 0) {
            unsigned count = (p[0xa0] + 1) & 255;
            p[0xa0] = (uint8_t)count;
            if (count == 10) {
                f->shake = 4;
                f->broken = 1;
                p[0xe0] = 0;
                if (!ki2_scenery_prop_sequence_init(p, a, 125)) {
                    return 0;
                }
                f->trigger = 28;
                prop_sound(c, 13);
                return order_move(s, i);
            }
            prop_sound(c, p[0xac]);
            p[0xf8] = 30;
            puthalf(p + 0xe4, byte(c->fighter[contact][0x24]) * 128);
            p[0xe7] = 4;
        }
    }
    if (p[0xe7]) {
        --p[0xe7];
    }
    if (p[0xf8]) {
        unsigned timer = --p[0xf8];
        if (!(timer & 1)) {
            putword(p + 4, word(p + 4) ^ 512u);
            putword(p + 12, word(p + 12) ^ 512u);
        }
    }
    return order_move(s, i);
}

/* Types 1a and 25: falling debris. */
static int debris_prop_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                            const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    int32_t delta[2] = {0};
    ki2_scenery_debris_horizontal(p, delta);
    ki2_scenery_debris_vertical(p);
    if (!sequence_step(s, i, a)) {
        return 0;
    }
    puthalf(p + 0x5a, ki_fx_le16(p + 0x5a) + 128);
    if (p[0xa0]) {
        --p[0xa0];
    } else if (p[0x3a] && !(c->frame & p[0x3a])) {
        ++p[0x97];
    }
    puthalf(p + 0x58, ki_fx_le16(p + 0x58) + half(p + 0x38));
    if (!word(p + 0x20)) {
        memset(p, 0, 256);
    }
    return 1;
}

static int landing_burst_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i) {
    uint8_t *p = s->actor[i];
    /* Original085c8: Stone's landing burst scales both packed halfwords with
     * one wrapping word add. It does not run the painter-rank owner. */
    p[0x8e] = 9;
    if (!word(p + 0x20) && !ki2_scenery_prop_sequence_init(p, a, p[0x56])) {
        return 0;
    }
    if (!sequence_step(s, i, a)) {
        return 0;
    }
    uint32_t packed = word(p + 0x58) + word(p + 0x38);
    putword(p + 0x58, packed);
    unsigned scale = packed & 0x7fff;
    if (scale < 512) {
        memset(p, 0, 256);
        return 1;
    }
    if ((int)scale >= half(p + 0xd4)) {
        int velocity = half(p + 0xd6);
        puthalf(p + 0x38, velocity);
        puthalf(p + 0x3a, velocity);
    }
    return 1;
}

/* Type 22: a flickering flame; on Stonehenge it can throw debris. */
static int flame_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                      const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    if (!c->random) {
        return 0;
    }
    if (s->slot == KI2_STAGE_STONEHENGE) {
        if (c->intro) {
            p[0x97] = 36;
            p[0x95] = 1;
        } else {
            p[0x95] = 0;
        }
    }
    p[0x8e] = 9;
    if (!word(p + 0x20) && !ki2_scenery_prop_sequence_init(p, a, p[0x56])) {
        return 0;
    }
    if (!sequence_step(s, i, a)) {
        return 0;
    }
    if (p[0x97]) {
        --p[0x97];
    }
    int velocity = half(p + 0x38);
    if (!(c->random(c->random_context) & 127)) {
        if (velocity < 0) {
            if (s->slot == KI2_STAGE_STONEHENGE) {
                if (c->stone_fire) {
                    if (!c->debris ||
                        !ki2_scenery_debris_spawn(s, a, c->debris, i, 0x88007e10, 0, 0x3000, 0,
                                                  c->rate, c->random, c->random_context)) {
                        return 0;
                    }
                } else if (!c->ambient_only) {
                    return 0;
                }
            }
            velocity = 1024;
            puthalf(p + 0x42, 384);
        } else {
            velocity = -128;
            puthalf(p + 0x42, 224);
        }
        puthalf(p + 0x38, velocity);
    }
    int scale = (int)ki_fx_le16(p + 0x5a) + velocity;
    if (scale < 4096) {
        scale = 4096;
    }
    if (scale < 12288) {
        puthalf(p + 0x5a, scale);
    }
    return order_move(s, i);
}

/* Type 28 on the Jungle: a prop that breaks over five hits. */
static int jungle_breakable_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                                 const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    if (s->slot != KI2_STAGE_JUNGLE || !c->debris || !c->random || p[0x56] < 1 || p[0x56] > 5) {
        return 0;
    }
    puthalf(p + 0x34, 5);
    if (ki2_scenery_prop_contact(p, c, 0x30081008, 0, 0) >= 0) {
        prop_sound(c, p[0xac]);
        if (p[0x56] != 5) {
            ++*c->break_count;
            ++p[0x56];
            if (!ki2_scenery_debris_spawn(s, a, c->debris, i, 0x88007d80, 3, (6 - p[0x56]) * 4096,
                                          0, c->rate, c->random, c->random_context)) {
                return 0;
            }
        }
    }
    p[0x14] = p[0x56];
    return order_move(s, i);
}

/* Type 2d on Stonehenge: a stone that breaks over six hits. */
static int stone_body_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                           const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    if (!c->break_count || p[0x56] < 1 || p[0x56] > 6) {
        return 0;
    }
    puthalf(p + 0x34, 1);
    uint32_t frame = p[0x56], shifted = frame << 27, box = 0x50081008u - (shifted + (shifted >> 2));
    if (ki2_scenery_prop_contact(p, c, box, 0, 0) >= 0 && frame != 6) {
        if (frame == 5) {
            *c->break_count = 5;
        }
        prop_sound(c, p[0xac]);
        p[0x56] = (uint8_t)++frame;
        if (!c->debris || !c->random ||
            !ki2_scenery_debris_spawn(s, a, c->debris, i, 0x88007de0, 3, (6 - (int)frame) * 4096, 0,
                                      c->rate, c->random, c->random_context)) {
            return 0;
        }
    }
    p[0x14] = p[0x56];
    return order_move(s, i);
}

/* Type 2b on the Street: a prop that breaks over three hits. */
static int street_body_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                            const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    puthalf(p + 0x34, p[0x56]);
    if (p[0xe0] && ki2_scenery_prop_contact(p, c, 0x30081008, 0, 0) >= 0) {
        unsigned frame = (unsigned)ki_fx_le16(p + 0x14);
        if (!frame) {
            frame = 1;
        }
        ++frame;
        puthalf(p + 0x14, frame);
        if (frame == 3) {
            p[0xe0] = 0;
        }
        prop_sound(c, p[0xac]);
        if (!c->debris || !c->random ||
            !ki2_scenery_debris_spawn(s, a, c->debris, i, 0x88007d98, 4, 0x3000, 0, c->rate,
                                      c->random, c->random_context)) {
            return 0;
        }
    }
    return order_move(s, i);
}

/* Types 28, 2d and 2b without their breaking: only the pose. */
static int breakable_ambient_step(Ki2SceneryProps *s, unsigned i) {
    uint8_t *p = s->actor[i];
    unsigned kind = p[0];
    if (kind == 0x28) {
        puthalf(p + 0x34, 5);
        p[0x14] = p[0x56];
    } else if (kind == 0x2d) {
        puthalf(p + 0x34, 1);
        p[0x14] = p[0x56];
    } else {
        puthalf(p + 0x34, p[0x56]);
    }
    return order_move(s, i);
}

/* Type 32: a prop that swings when hit. */
static int swinging_prop_step(Ki2SceneryProps *s, unsigned i, const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    int contact = ki2_scenery_prop_contact(p, c, 0x60005028, 0x187, 4096);
    if (contact >= 0) {
        prop_sound(c, p[0xac]);
        p[0xf8] = 20;
        int impulse = p[0x56] == 2 ? 640 : -640;
        impulse ^= byte(c->fighter[contact][0x24]);
        if (!c->attack_life[contact]) {
            impulse = -impulse;
        }
        puthalf(p + 0x38, impulse);
    }
    unsigned timer = p[0xf8];
    if (timer) {
        p[0xf8] = (uint8_t)--timer;
    }
    if (timer & 1) {
        putword(p + 12, word(p + 12) ^ 256);
    }
    unsigned phase = ki2_scenery_prop_sway(p, p[0x56] == 2 ? 24 : 17, p[0x56] == 2 ? 19 : 15);
    p[0x14] = (uint8_t)(((phase / 216) + 1) | 1);
    return order_move(s, i);
}

/* Original0843c/08470. The ship's type35 uses its record's force and additive renderer;
 * type36/type2c always take the contact branch. */
static int hanging_prop_step(Ki2SceneryProps *s, unsigned i, const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    unsigned kind = p[0];
    if (kind == 0x35) {
        if (!c->intro) {
            p[0x95] = 0;
        }
        p[0x8e] = 18;
        p[0x94] = 6;
    }
    if (kind != 0x35 || p[0xe0] == 9) {
        int contact = ki2_scenery_prop_contact(p, c, 0x60e05028, 0x87, 4096);
        if (contact >= 0) {
            prop_sound(c, p[0xac]);
            if (kind == 0x35) {
                p[0xf8] = 26;
            }
            int impulse = s->slot == KI2_STAGE_SHIP ? 448 : 192;
            impulse ^= byte(c->fighter[contact][0x24]);
            if (!c->attack_life[contact]) {
                impulse = -impulse;
            }
            puthalf(p + 0x38, impulse);
        }
    }
    unsigned phase =
        ki2_scenery_prop_sway(p, kind == 0x35 ? p[0xe0] : 8, kind == 0x35 ? p[0xe0] : 7);
    p[0x14] = (uint8_t)((phase >> 8) + 1);
    if (p[0xf8]) {
        unsigned timer = --p[0xf8];
        if (!(timer & 1)) {
            unsigned mask = s->slot == KI2_STAGE_SPACESHIP ? 512 : 256;
            putword(p + 4, word(p + 4) ^ mask);
            putword(p + 12, word(p + 12) ^ mask);
        }
    }
    return order_move(s, i);
}

/* Original074b0. Sound/global broken-object accounting are host events; the actor's animation,
 * contact cooldown and deletion live here. */
static int breakable_object_step(Ki2SceneryProps *s, unsigned i, const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    unsigned timer = p[0xb4];
    if (!timer && ki2_scenery_prop_contact(p, c, 0x30183018, 0, 0) >= 0) {
        prop_sound(c, p[0xac]);
        timer = 11;
        if (c->break_count) {
            ++*c->break_count;
        }
    }
    puthalf(p + 0x34, 1);
    unsigned frame = p[0xe0];
    if (timer) {
        p[0xb4] = (uint8_t)++timer;
        if (timer >= 90) {
            memset(p, 0, 256);
            return 1;
        }
        frame = timer / 3;
    }
    p[0x14] = (uint8_t)frame;
    return order_move(s, i);
}

/* Original080a8: Stonehenge subtype0 has a trail; nonzero body fragments have separate large/small
 * landing bursts behind the body profile. */
static int fragment_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                         const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    if (s->slot == KI2_STAGE_STONEHENGE && (p[0x63] ? !c->stone_bodies : !c->stone_fire)) {
        return 0;
    }
    if (s->slot != KI2_STAGE_STONEHENGE && !p[0x63]) {
        return 0;
    }
    ki2_scenery_debris_vertical(p);
    if (s->slot == KI2_STAGE_STONEHENGE && integer(p + 12) < 0) {
        uint32_t growth = 0x04000400, limits = 0xff802800;
        if (!p[0x63]) {
            if ((integer(p + 8) >> 8) < 289) {
                prop_sound(c, 9);
            }
        } else if (ki_fx_le16(p + 0x58) < 0xc00) {
            growth = 0x01000100;
            limits = 0xffc01000;
        } else {
            int screen_x = half(p + 0x6a) + 50;
            if (screen_x >= 0 && screen_x < 0x334) {
                prop_sound(c, 8);
            }
            if (!c->debris || !c->random ||
                !ki2_scenery_debris_spawn(s, a, c->debris, i, 0x88007df8, 3, 0x1000, 0, c->rate,
                                          c->random, c->random_context)) {
                return 0;
            }
            growth = 0x02000200;
            limits = 0xffa01c00;
        }
        putword(p + 0x38, growth);
        p[0] = 0x2f;
        putword(p + 0xd4, limits);
        putword(p + 0x20, 0);
        p[0x56] = 67;
        p[0x61] = 0;
        putword(p + 12, 0);
        putword(p + 0x98, 0);
        return ki2_scenery_prop_step(s, a, i, c);
    }
    if (s->slot == KI2_STAGE_MUSEUM) {
        puthalf(p + 16, 64);
        putword(p + 0x3c, 0);
    } else {
        int32_t height = integer(p + 12);
        if (height < 0) {
            putword(p + 16, (uint32_t)(64 - (integer(p + 16) >> 1)));
            p[0x24] = (uint8_t)-byte(p[0x24]);
            putword(p + 0x38, 0x00400040);
            height = 0;
            putword(p + 12, 0);
        }
        putword(p + 0x98, (uint32_t)height);
        uint32_t scale = word(p + 0x58) - word(p + 0x38);
        putword(p + 0x58, scale);
        if (!scale) {
            memset(p, 0, 256);
            return 1;
        }
    }
    int32_t delta[2] = {0};
    ki2_scenery_debris_horizontal(p, delta);
    if (!sequence_step(s, i, a)) {
        return 0;
    }
    if (s->slot == KI2_STAGE_STONEHENGE && !p[0x63]) {
        int32_t position[3] = {integer(p + 4), integer(p + 8), integer(p + 12)};
        if (!c->particles ||
            !ki2_scenery_stone_trail(c->particles, position, c->random, c->random_context)) {
            return 0;
        }
    }
    if (s->slot == KI2_STAGE_MUSEUM && !word(p + 0x20)) {
        memset(p, 0, 256);
        return 1;
    }
    unsigned rank = integer(p + 0x70) < 0x1080 ? 30 : 1;
    if (s->slot == KI2_STAGE_STONEHENGE && !p[0x63] && rank == 30 &&
        ((uint32_t)integer(p + 8) >> 8) >= 30) {
        rank = 39;
    }
    uint8_t old = p[0x54];
    p[0x54] = (uint8_t)rank;
    int ok = order_move(s, i);
    p[0x54] = old;
    return ok;
}

/* Type 23 sequence 84 on the Jungle: a hanging prop that sheds particles when hit. */
static int jungle_hanging_step(Ki2SceneryProps *s, unsigned i, const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    if (!c->particles || !c->random || p[0xe0] != 7) {
        return 0;
    }
    int contact = ki2_scenery_prop_contact(p, c, 0x50184020, p[0xe0], p[0x14]);
    if (contact >= 0) {
        prop_sound(c, p[0xac]);
        p[0xf8] = 30;
        puthalf(p + 0xe4, byte(c->fighter[contact][0x24]) * 128);
        p[0xe7] = 4;
    }
    if (p[0xe7]) {
        --p[0xe7];
        int32_t position[3] = {integer(p + 4), integer(p + 8), integer(p + 12)};
        if (!ki2_scenery_hanging_emit(c->particles, position, half(p + 0xe4), c->random,
                                      c->random_context)) {
            return 0;
        }
    }
    if (p[0xf8]) {
        unsigned timer = --p[0xf8];
        if (!(timer & 1)) {
            putword(p + 4, word(p + 4) ^ 256);
            putword(p + 12, word(p + 12) ^ 256);
        }
    }
    return order_move(s, i);
}

/* Type 23 in Street slots 9 and 10: signs that fall after a hit. */
static int street_sign_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                            const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    if (!c->break_count || p[0xe7] || (p[0xe0] != 0x82 && p[0xe0] != 0) ||
        (p[0x56] != (i == 9 ? 91 : 90) && p[0x56] != 99)) {
        return 0;
    }
    if (p[0xe0] && ki2_scenery_prop_contact(p, c, 0x50184020, p[0xe0], p[0x14]) >= 0) {
        if (i == 9 && s->actor[10][0] == 35 && s->actor[10][0x56] == 90) {
            puthalf(s->actor[10] + 0x44, ki_fx_le16(p + 0x44) + 0x4000);
            s->actor[10][0xe0] = 0x82;
        }
        prop_sound(c, p[0xac]);
        p[0xf8] = 30;
    }
    if (p[0xf8]) {
        unsigned timer = --p[0xf8];
        if (byte(p[0xe0]) < 0 && ++p[0xa0] == 1) {
            p[0xe0] = 0;
            ++*c->break_count;
            if (!c->debris || !c->random ||
                !ki2_scenery_debris_spawn(s, a, c->debris, i, 0x88007db0, 3, 0x3000, 0, c->rate,
                                          c->random, c->random_context)) {
                return 0;
            }
            putword(p + 0x20, 0);
            putword(p + 12, word(p + 12) + 0x800);
            p[0x56] = 99;
        }
        if (!(timer & 1)) {
            putword(p + 4, word(p + 4) ^ 256);
            putword(p + 12, word(p + 12) ^ 256);
        }
    }
    return order_move(s, i);
}

/* Type 23 in Street slot 2, sequence 88: a prop that turns into a weather emitter when broken. */
static int street_emitter_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                               const Ki2SceneryContact *c) {
    uint8_t *p = s->actor[i];
    if (p[0xe7] || (p[0xe0] != 0x82 && p[0xe0] != 0)) {
        return 0;
    }
    if (p[0xe0] && ki2_scenery_prop_contact(p, c, 0x50184020, p[0xe0], p[0x14]) >= 0) {
        prop_sound(c, p[0xac]);
        p[0xf8] = 30;
    }
    if (p[0xf8]) {
        unsigned timer = --p[0xf8];
        /* Street bypasses the other stages' countdown20 gate (07ab4). */
        if (byte(p[0xe0]) < 0 && ++p[0xa0] == 1) {
            p[0xe0] = 0;
            if (c->break_count) {
                ++*c->break_count;
            }
            if (!c->debris || !ki2_scenery_debris_spawn(s, a, c->debris, i, 0x88007dc8, 3, 0, 0,
                                                        c->rate, c->random, c->random_context)) {
                return 0;
            }
            p[0] = 0x24;
            p[0x5b] = 64;
            putword(p + 4, (uint32_t)sub(integer(p + 4), 3584));
            putword(p + 12, (uint32_t)add(integer(p + 12), 4608));
            return 1;
        }
        if (!(timer & 1)) {
            putword(p + 4, word(p + 4) ^ 256);
            putword(p + 12, word(p + 12) ^ 256);
        }
    }
    return order_move(s, i);
}

/* Type33's destructive-contact branch is separate from its ambient script; callers must not claim
 * this leaf covers that destruction lifecycle. */
static int scripted_prop_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                              const Ki2SceneryContact *c, unsigned reinitialize) {
    uint8_t *p = s->actor[i];
    unsigned kind = p[0];
    if ((kind == 35 || kind == 0x26) && !reinitialize &&
        (!c->intro || (s->slot != KI2_STAGE_SHIP && c->intro == 60))) {
        p[0x95] = 0;
    }
    if (reinitialize || !word(p + 0x20)) {
        if (kind == 35 && p[0x56] == 91) {
            putword(p + 0x98, 0x3000);
        }
        if (!ki2_scenery_prop_sequence_init(p, a, p[0x56])) {
            return 0;
        }
        if ((kind == 35 || kind == 0x26) && p[0xe1]) {
            puthalf(p + 0x34, p[0xe1]);
        }
    }
    if (!sequence_step(s, i, a)) {
        return 0;
    }
    if (kind == 35 && s->slot == KI2_STAGE_SPACESHIP && c->spaceship) {
        return spaceship_impact_step(s, a, i, c);
    }
    if (kind == 35 && s->slot == KI2_STAGE_JUNGLE && p[0x56] == 84 && c->hanging_effects) {
        return jungle_hanging_step(s, i, c);
    }

    if (p[0x56] == 88) {
        int x = half(p + 0x6a);
        if (x < 0) {
            x = 0;
        }
        if (x > 119) {
            x = 119;
        }
        p[0x14] = (uint8_t)((119 - x) / 6 + 1);
    }
    if (kind == 35 && c->street_signs && s->slot == KI2_STAGE_STREET && (i == 9 || i == 10)) {
        return street_sign_step(s, a, i, c);
    }
    if (kind == 35 && c->street_emitter && s->slot == KI2_STAGE_STREET && i == 2 && p[0x56] == 88) {
        return street_emitter_step(s, a, i, c);
    }
    if (p[0xe7] || p[0xf8] || (p[0xe0] && !c->ambient_only)) {
        return 0;
    }
    return order_move(s, i);
}

int ki2_scenery_prop_step(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a, unsigned i,
                          const Ki2SceneryContact *c) {
    if (!s || !a || !c || i < 2 || i >= 40) {
        return 0;
    }
    uint8_t *p = s->actor[i];
    unsigned kind = p[0];
    unsigned reinitialize = 0;
    if (kind == 0x26 && c->ambient_only) {
        if (!c->random) {
            return 0;
        }
        reinitialize = (c->random(c->random_context) & 127) == 0;
        if (reinitialize && c->secondary_glows && !ki2_scenery_glow_spawn(s, a, i, c->rate)) {
            return 0;
        }
    }
    if (kind == 0x33 && c->destruction) {
        int handled = destruction_step(s, a, i, c);
        if (handled >= 0) {
            return handled;
        }
    }
    if (kind == 0x27) {
        if (!word(p + 0x20)) {
            memset(p, 0, 256);
            return 1;
        }
        unsigned mask = p[0x3a] >> 1;
        if (p[0x3a] && !(c->frame & mask)) {
            ++p[0x97];
        }
    }
    if (kind == 0x24) {
        return c->weather && ki2_scenery_weather_emit(s, a, c->weather, i, c->frame, c->intro, 0,
                                                      c->random, c->random_context);
    }
    if (kind == 0x1a || kind == 0x25) {
        return debris_prop_step(s, a, i, c);
    }
    if (kind == 0x2f) {
        return landing_burst_step(s, a, i);
    }
    if (kind == 0x22) {
        return flame_step(s, a, i, c);
    }
    if (kind == 0x28 && c->break_count) {
        return jungle_breakable_step(s, a, i, c);
    }
    if (kind == 0x2d && s->slot == KI2_STAGE_STONEHENGE && c->stone_bodies) {
        return stone_body_step(s, a, i, c);
    }
    if (kind == 0x2b && s->slot == KI2_STAGE_STREET && c->street_bodies) {
        return street_body_step(s, a, i, c);
    }
    if ((kind == 0x28 || kind == 0x2d || kind == 0x2b) && c->ambient_only) {
        return breakable_ambient_step(s, i);
    }
    if (kind == 50) {
        return swinging_prop_step(s, i, c);
    }
    if (kind == 0x35 || kind == 0x36 || kind == 0x2c) {
        return hanging_prop_step(s, i, c);
    }
    if (kind == 0x17) {
        return breakable_object_step(s, i, c);
    }
    if (kind == 0x29) {
        return fragment_step(s, a, i, c);
    }
    if (kind == 35 || kind == 51 || (kind == 0x26 && c->ambient_only) || kind == 0x27) {
        return scripted_prop_step(s, a, i, c, reinitialize);
    }
    return 0;
}

void ki2_scenery_prop_project(uint8_t p[256], const KiLayeredCamera *camera) {
    const float factor = 0.0000152000002344721f;
    float world[1][3] = {{(float)integer(p + 4) * factor, (float)integer(p + 12) * factor + 3,
                          (float)integer(p + 8) * factor}};
    int32_t point[3] = {integer(p + 0x68), integer(p + 0x6c), 0};
    KiLayeredCamera c = *camera;
    c.value[11] -= 8 * 65536;
    ki_layered_project_count(&c, world, (int32_t (*)[3])point, 1);
    putword(p + 0x68, (uint32_t)point[0]);
    putword(p + 0x6c, (uint32_t)point[1]);
    putword(p + 0x70, p[1] ? 4096 : (uint32_t)(point[2] >> 9));
}

void ki2_scenery_prop_project_bob(uint8_t *p, const KiLayeredCamera *camera, int bob) {
    ki2_scenery_prop_project(p, camera);
    putword(p + 0x6c, (uint32_t)sub(integer(p + 0x6c), bob * 65536));
}

static int world_project_x(const KiLayeredCamera *c, int32_t x, int32_t depth, int32_t elevation,
                           int32_t *out) {
    const float factor = 0.0000152000002344721f;
    float world[1][3] = {{(float)x * factor, (float)elevation * factor + 3, (float)depth * factor}};
    int32_t point[1][3] = {{0}};
    KiLayeredCamera camera = *c;
    camera.value[11] -= 8 * 65536;
    ki_layered_project_count(&camera, world, point, 1);
    if (!point[0][2]) {
        return 0;
    }
    *out = point[0][0];
    return 1;
}

int ki2_scenery_world_x(const KiLayeredCamera *c, int32_t screen_x, int32_t depth,
                        int32_t elevation, int32_t *out) {
    if (!c || !out || c->value[4] || depth < 0 || depth > 524288 || elevation < -65536 ||
        elevation > 262144) {
        return 0;
    }
    int32_t low = -262144, high = 524288, x0, x1;
    /* With yaw0, depth is independent of X and the original finite projection
     * window admits one contiguous interval. A far search endpoint can be
     * rejected even while the on-screen fighter is valid (Ship's left edge).
     * Find the valid interval before inverting; never widen the source projector. */
    int32_t anchor = low + (high - low) / 2, anchor_x;
    if (!world_project_x(c, anchor, depth, elevation, &anchor_x)) {
        return 0;
    }
    if (!world_project_x(c, low, depth, elevation, &x0)) {
        int32_t invalid = low, valid = anchor;
        while (valid - invalid > 1) {
            int32_t mid = invalid + (valid - invalid) / 2, value;
            if (world_project_x(c, mid, depth, elevation, &value)) {
                valid = mid;
            } else {
                invalid = mid;
            }
        }
        low = valid;
        if (!world_project_x(c, low, depth, elevation, &x0)) {
            return 0;
        }
    }
    if (!world_project_x(c, high, depth, elevation, &x1)) {
        int32_t valid = anchor, invalid = high;
        while (invalid - valid > 1) {
            int32_t mid = valid + (invalid - valid) / 2, value;
            if (world_project_x(c, mid, depth, elevation, &value)) {
                valid = mid;
            } else {
                invalid = mid;
            }
        }
        high = valid;
        if (!world_project_x(c, high, depth, elevation, &x1)) {
            return 0;
        }
    }
    if (x0 >= x1 || screen_x < x0 || screen_x > x1) {
        return 0;
    }
    while (high - low > 1) {
        int32_t mid = low + (high - low) / 2, value;
        if (!world_project_x(c, mid, depth, elevation, &value)) {
            return 0;
        }
        if (value < screen_x) {
            low = mid;
            x0 = value;
        } else {
            high = mid;
            x1 = value;
        }
    }
    *out = (int64_t)screen_x - x0 <= (int64_t)x1 - screen_x ? low : high;
    return 1;
}

/* Original19af4/19c10 uniform half blend ignores ordinary AA flags. It is not
 * equivalent to drawing an opaque sprite and fading the completed rectangle. */
static void half_sprite(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                        const uint16_t *palette, unsigned reflection, const uint8_t *limit) {
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2),
        height = ki_fx_le16(raw + 6), d = v->facing;
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - d * ox * v->scale_x,
        yq = (v->screen_y_q16 >> 8) * 16 + 2048 +
             (reflection ? -1 : 1) * (oy - (reflection ? 4 : 0)) * v->scale_y;
    int y = yq >> 12, x0 = xq >> 12, phase_x = (xq & 4095) ^ (d < 0 ? 4095 : 0),
        rows = height * v->scale_y >> 12, phase_y = ((yq & 4095) ^ (reflection ? 0 : 4095)) + 4096;
    int width = ki_fx_le16(raw + 4) * v->scale_x >> 12;
    /* Original19ea0 enlarged mirrored rows stop before the left address.
     * The shrinking path1a128 stops after crossing it, so column0 is drawn. */
    int left = d < 0 && v->scale_x >= 4096 && (x0 >= 312 || x0 - width < 0) ? 1 : 0;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int output = 0; output < rows; ++output, y += reflection ? 1 : -1) {
        phase_y -= 4096;
        if (phase_y <= 4095) {
            do {
                if (limit && next >= limit) {
                    return;
                }
                phase_y += v->scale_y;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (phase_y <= (v->scale_x < 4096 ? 4095 : d * 2));
        }
        int x = x0, phase = phase_x;
        const uint8_t *p = row;
        while (p < end) {
            unsigned skip = p[1], n = p[2];
            p += 3;
            phase += (int)skip * v->scale_x;
            x += d * (phase >> 12);
            phase &= 4095;
            for (unsigned j = 0; j < n; ++j) {
                unsigned color = palette[p[j] >> 1];
                phase += v->scale_x;
                unsigned count = (unsigned)phase >> 12;
                phase &= 4095;
                while (count--) {
                    ki_fx_bounded_pixel(pixels, x, y, color, 2, 0, left, 312);
                    x += d;
                }
            }
            p += n;
        }
    }
}

/* The same original90 ground-reflection renderer also handles fighters.
 * Borrow raw art/palette; validate RLE bounds before touching the framebuffer. */
int ki2_street_reflect_raw(uint16_t pixels[76800], int32_t x, int32_t y, unsigned sx, unsigned sy,
                           int facing, const uint8_t *raw, size_t bytes,
                           const uint16_t palette[128]) {
    if (!pixels || !raw || !palette || bytes < 9 || !sx || !sy || sx > 65536 || sy > 65536 ||
        (facing != 1 && facing != -1) || x < -65536000 || x > 65536000 || y < -65536000 ||
        y > 65536000) {
        return 0;
    }
    unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    if (width > 2048 || height > 2048 || ox < -2048 || ox > 2048 || oy < -2048 || oy > 2048) {
        return 0;
    }
    size_t at = 8;
    for (unsigned row = 0; row < height; ++row) {
        if (at >= bytes || !raw[at] || raw[at] > bytes - at) {
            return 0;
        }
        size_t end = at + raw[at], p = at + 1;
        while (p < end) {
            if (end - p < 3 || raw[p + 2] > end - p - 3) {
                return 0;
            }
            p += 3 + raw[p + 2];
        }
        at = end;
    }
    KiHitEffectVisual view = {x, y, (int32_t)sx, (int32_t)sy, facing, 0};
    half_sprite(pixels, &view, raw, palette, 1, raw + bytes - 5);
    return 1;
}

/* Original032d8's flag9 mask selects renderer1 ->30 at17c44. It shades
 * destination runs without sampling their color bytes; edge stores retain75%. */
static void weather_mask_pixel(uint16_t *pixels, int x, int y, int edge) {
    if ((unsigned)y >= 240 || (unsigned)x >= 320) {
        return;
    }
    unsigned d = pixels[y * 320 + x];
    pixels[y * 320 + x] = (uint16_t)(edge ? d - ((d & 0x739c) >> 2) : (d & 0x7bde) >> 1);
}

static void weather_mask_sprite(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw) {
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2),
        height = ki_fx_le16(raw + 6), d = v->facing;
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - d * ox * v->scale_x,
        yq = (v->screen_y_q16 >> 8) * 16 + 2048 + oy * v->scale_y;
    int y = yq >> 12, x0 = xq >> 12, rows = height * v->scale_y >> 12,
        phase_y = ((yq & 4095) ^ 4095) + 4096;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int output = 0; output < rows; ++output, --y) {
        phase_y -= 4096;
        if (phase_y <= 4095) {
            int increment = output ? v->scale_y : v->scale_y >> 1;
            if (increment <= 0) {
                return;
            }
            do {
                phase_y += increment;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (phase_y <= 4095);
        }
        int x = x0, phase = xq & 4095;
        const uint8_t *p = row;
        while (p < end) {
            unsigned skip = p[1], n = p[2];
            p += 3 + n;
            phase += (int)skip * v->scale_x;
            x += d * (phase >> 12);
            phase &= 4095;
            phase += (int)n * v->scale_x;
            int count = phase >> 12;
            phase &= 4095;
            int end_x = x + d * count;
            if (count) {
                if (d > 0) {
                    if (x >= 312) {
                        break;
                    }
                    if (end_x <= 0) {
                        x = end_x;
                        continue;
                    }
                    int start = x < 0 ? 0 : x, finish = end_x > 312 ? 312 : end_x;
                    weather_mask_pixel(pixels, start - 1, y, 1);
                    for (int at = start; at < finish; ++at) {
                        weather_mask_pixel(pixels, at, y, 0);
                    }
                    x = end_x;
                } else {
                    if (x < 0) {
                        break;
                    }
                    if (end_x >= 312) {
                        x = end_x;
                        continue;
                    }
                    int start = x >= 312 ? 311 : x, finish = end_x < -1 ? -1 : end_x;
                    weather_mask_pixel(pixels, start + 1, y, 1);
                    for (int at = start; at > finish; --at) {
                        weather_mask_pixel(pixels, at, y, 0);
                    }
                    x = end_x;
                }
            }
            weather_mask_pixel(pixels, x, y, 1);
        }
    }
}

static int draw_group(uint16_t *pixels, const uint8_t *p, const Ki2StageAsset *a,
                      const Ki2SceneryPropAsset *c, const Ki2SceneryParticleAsset *particles,
                      uint32_t group, unsigned additive, unsigned reflection) {
    const uint8_t *h = source(a, group, 8);
    unsigned frame = p[0x14] ? p[0x14] : 1, frames = h ? h[2] : 0;
    if (frame > frames) {
        frame = frames;
    }
    if (!frame) {
        return 0;
    }
    const uint8_t *entry = source(a, group + 4 + frame * 4, 4);
    if (!entry) {
        return 0;
    }
    uint32_t raw_address = group + word(entry);
    const uint8_t *raw = source(a, raw_address, 8);
    if (!raw) {
        return 0;
    }
    unsigned height = ki_fx_le16(raw + 6);
    uint64_t row = (uint64_t)raw_address + 8;
    if (height > 2048) {
        return 0;
    }
    for (unsigned i = 0; i < height; ++i) {
        if (row > UINT32_MAX) {
            return 0;
        }
        const uint8_t *r = source(a, (uint32_t)row, 1);
        if (!r || !*r || !source(a, (uint32_t)row, *r)) {
            return 0;
        }
        row += *r;
    }
    unsigned mask = (p[0x95] & 9) == 9 && p[0x94] == 0;
    uint16_t palette[128] = {0};
    if (mask) {
    } else if (additive) {
        unsigned color = p[0x8e], fade = (p[0x97] & 62) >> 1;
        if (color >= 19) {
            return 0;
        }
        for (unsigned i = 0; i < 32; ++i) {
            palette[i] = particles->additive[color][32 + i - fade];
        }
    } else {
        unsigned color = p[0x8c];
        if (color >= 128 || !(c->palette_mask[color >> 3] & (1u << (color & 7)))) {
            return 0;
        }
        for (unsigned i = 0; i < 128; ++i) {
            palette[i] = (uint16_t)ki_fx_le16(c->palettes + color * 256 + i * 2);
        }
    }
    int32_t sx = integer(p + 0x70), sy = sx;
    if (ki_fx_le16(p + 0x58)) {
        sx = (int32_t)(((uint32_t)sx * ki_fx_le16(p + 0x58)) >> 12);
    }
    if (ki_fx_le16(p + 0x5a)) {
        sy = (int32_t)(((uint32_t)sy * ki_fx_le16(p + 0x5a)) >> 12);
    }
    if (sx <= 0 || sy <= 0) {
        return 1;
    }
    /* Debris can pass close to the camera. Original02fd8/02ff4 retains the low
     * 32 product bits then shifts12, allowing up to1048575, without a16x cap. */
    if ((sx > 65536 || sy > 65536) && p[0] != 0x29 && p[0] != 0x2f) {
        return 0;
    }
    if (sx > 1048575 || sy > 1048575) {
        return 0;
    }
    KiHitEffectVisual view = {signed_word((uint32_t)(integer(p + 0x68) >> 8) * 256),
                              signed_word((uint32_t)(integer(p + 0x6c) >> 8) * 256),
                              sx,
                              sy,
                              byte(p[0x24]) < 0 ? -1 : 1,
                              (int)additive};
    if (mask) {
        weather_mask_sprite(pixels, &view, raw);
    } else if (p[0x94] == 144) {
        half_sprite(pixels, &view, raw, palette, reflection, NULL);
    } else {
        ki_hit_effect_draw_bounds_raw(pixels, &view, raw, palette, 0, 312);
    }
    return 1;
}

static uint32_t linked_group(const Ki2StageAsset *a, uint32_t group, unsigned id) {
    for (unsigned guard = 0; guard < 256; ++guard) {
        const uint8_t *h = source(a, group, 8);
        if (!h) {
            return 0;
        }
        if (h[0] == id) {
            return group;
        }
        uint32_t size = word(h + 4);
        if (size < 8 || group > UINT32_MAX - size) {
            return 0;
        }
        group += size;
    }
    return 0;
}

int ki2_scenery_prop_draw(uint16_t pixels[76800], const uint8_t p[256], const Ki2StageAsset *a,
                          const Ki2SceneryPropAsset *c, const Ki2SceneryParticleAsset *particles) {
    if (!pixels || !p || !a || !c || !particles || p[0x55] != 16) {
        return 0;
    }
    const uint8_t *base = source(a, 0x886181f0, 4);
    if (!base) {
        return 0;
    }
    uint32_t group = word(base);
    if (p[0] == 0x1a) {
        a = &c->weather_art;
        group = a->address;
    }
    group = linked_group(a, group, ki_fx_le16(p + 0x34));
    if (!group) {
        return 0;
    }
    unsigned style = p[0x94];
    if (style != 0 && style != 4 && style != 6 && style != 20 && style != 96 && style != 144) {
        return 0;
    }
    if (style == 20 && p[0] != 0x29 && p[0] != 0x2f) {
        return 0; /* Qualified source class70 fireball. */
    }
    if (style == 4 || style == 6 || style == 20) {
        /* Original030a8/031d4: scenery's glow uses the next linked group, then
         * the ordinary sprite. The duplicate group ID is intentional. */
        if (!(p[0x95] & 0x14) && p[0x97] != 95) {
            const uint8_t *h = source(a, group, 8);
            if (!h) {
                return 0;
            }
            uint32_t size = word(h + 4);
            if (size < 8 || group > UINT32_MAX - size ||
                !draw_group(pixels, p, a, c, particles, group + size, 1, 0)) {
                return 0;
            }
        }
        if (p[0x95] & 1) {
            return 1;
        }
    }
    return draw_group(pixels, p, a, c, particles, group, style == 96, 0);
}

int ki2_scenery_street_reflection(uint16_t pixels[76800], const uint8_t p[256],
                                  const Ki2StageAsset *a, const Ki2SceneryPropAsset *c,
                                  const Ki2SceneryParticleAsset *particles) {
    if (!pixels || !p || !a || !c || !particles) {
        return 0;
    }
    /* Original02998..029d0: Street's initial reflected props use class70 and
     * require actor61>=20, with the source no-shadow flag clear. */
    if (!p[0] || p[0x61] < 20 || (p[0x95] & 2)) {
        return 1;
    }
    if ((p[0] != 0x23 && p[0] != 0x2b && p[0] != 0x29) || p[0x55] != 16) {
        return 0;
    }
    const uint8_t *base = source(a, 0x886181f0, 4);
    if (!base) {
        return 0;
    }
    uint32_t group = linked_group(a, word(base), ki_fx_le16(p + 0x34));
    if (!group) {
        return 0;
    }
    uint8_t reflected[256];
    memcpy(reflected, p, 256);
    reflected[0x94] = 144;
    uint32_t scale = (word(p + 0x70) * 288u) >> 8;
    int32_t floor_offset = signed_word(word(p + 0x98) * scale) >> 4;
    putword(reflected + 0x6c, (uint32_t)add(integer(p + 0x6c), floor_offset));
    return draw_group(pixels, reflected, a, c, particles, group, 0, 1);
}

/* Grounded Castle type32 profile of original17bc8/18874. The source masks
 * destination runs, samples at half the supplied Y rate and shears each row
 * towards its world-space light. SourceD0 bounds the actual frame data. */
static void castle_mask_pixel(uint16_t *pixels, int x, int y, unsigned edge) {
    if ((unsigned)y >= 240) {
        return;
    }
    int index = y * 320 + x;
    if (index < 0 || index >= 76800) {
        return;
    }
    unsigned color = pixels[index];
    pixels[index] = (uint16_t)(edge ? color - ((color & 0x739c) >> 2) : (color & 0x7bde) >> 1);
}

static int castle_mask_sprite(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                              const uint8_t *limit, int32_t shear) {
    if (v->scale_y < 2) {
        return 0;
    }
    int direction = v->facing;
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2),
        height = ki_fx_le16(raw + 6);
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - direction * ox * v->scale_x;
    int origin_y = ((oy - 4) * v->scale_y) >> 12;
    int yq = (v->screen_y_q16 >> 8) * 16 + 2048 - origin_y * v->scale_y;
    int y = yq >> 12, horizon = y, rows = height * v->scale_y >> 12;
    xq = add(xq, signed_word((uint32_t)((yq & 4095) ^ 4095) * (uint32_t)shear) >> 16);
    int x0 = xq >> 12, phase_x = (xq & 4095) ^ (direction < 0 ? 4095 : 0),
        phase_y = (yq & 4095) + 4096;
    if (y < 0) {
        return 1; /* Source pivot0 ground masks cull above the horizon. */
    }
    int width = ki_fx_le16(raw + 4) * v->scale_x >> 12, extent = y < rows / 2 ? y : rows / 2;
    int spread = signed_word((uint32_t)extent * (uint32_t)shear) >> 16;
    int left = x0 - (direction < 0 ? width : 0) + (spread < 0 ? spread : 0),
        right = x0 + (direction > 0 ? width : 0) + (spread > 0 ? spread : 0);
    if (left >= 312 || right <= 0) {
        return 1;
    }
    int destination_shift = 0;
    unsigned clipped = left < 0 || right > 312;
    int32_t origin = signed_word((uint32_t)xq << 4);
    /* Original17d80..17dc8 retains5720 separately from ordinary5728.
     * The fighter/scenery ground callers supply horizon pivot0. */
    int saved_xq = add((v->screen_x_q16 >> 8) * 16 + 2048,
                       signed_word((uint32_t)yq * (uint32_t)(shear >> 8)) >> 8);
    saved_xq = add(saved_xq, -direction * ox * v->scale_x);
    if (direction < 0) {
        saved_xq = signed_word((uint32_t)saved_xq ^ 4095u);
    }
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int output = 0; output < rows; ++output, ++y) {
        if (y >= 240) {
            return 1;
        }
        phase_y -= 4096;
        if (phase_y <= 4095) {
            int increment = !output || horizon >= 0 ? v->scale_y >> 1 : v->scale_y;
            do {
                if (next >= limit) {
                    return 1;
                }
                phase_y += increment;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (phase_y <= 4095);
        }
        if (row >= limit) {
            return 1;
        }
        int x = x0, phase = phase_x;
        const uint8_t *p = row;
        while (p < end) {
            unsigned skip = p[1], n = p[2];
            p += 3 + n;
            phase += (int)skip * v->scale_x;
            x += direction * (phase >> 12);
            phase &= 4095;
            phase += (int)n * v->scale_x;
            int count = phase >> 12;
            phase &= 4095;
            int stop = x + direction * count;
            if (count) {
                if (direction > 0) {
                    if (x >= 312) {
                        break;
                    }
                    if (x < 0) {
                        if (stop <= 0) {
                            x = stop;
                            continue;
                        }
                        x = 0;
                    }
                    if (stop > 312) {
                        stop = 312;
                    }
                    castle_mask_pixel(pixels, x - 1 + destination_shift, y, 1);
                    for (int at = x; at < stop; ++at) {
                        castle_mask_pixel(pixels, at + destination_shift, y, 0);
                    }
                } else {
                    if (x < 0) {
                        break;
                    }
                    if (x >= 312) {
                        if (stop >= 312) {
                            x = stop;
                            continue;
                        }
                        x = 311;
                        --stop;
                    }
                    if (stop < -1) {
                        stop = -1;
                    }
                    castle_mask_pixel(pixels, x + 1 + destination_shift, y, 1);
                    for (int at = x; at > stop; --at) {
                        castle_mask_pixel(pixels, at + destination_shift, y, 0);
                    }
                    if (x - stop == 3 && (x & 3) == 3 && (unsigned)y < 240 && x >= 2 && x < 320) {
                        pixels[y * 320 + x - 2 + destination_shift] =
                            pixels[y * 320 + x + destination_shift];
                    }
                }
                x = stop;
            }
            castle_mask_pixel(pixels, x + destination_shift, y, 1);
        }
        --horizon;
        if (horizon >= 0) {
            /* Grounded rack inputs finish/cull before the general horizon transition. */
            if (!horizon) {
                /*187d8 aligns the retained row address to1024 bytes even though rows
                 * are640 bytes. Unclipped runs keep the resulting linear framebuffer
                 * offset; clipped runs compare that address with their logical row. */
                destination_shift = -((y * 640) & 1023) / 2;
                x0 = saved_xq >> 12;
                if (clipped) {
                    x0 += destination_shift;
                    destination_shift = 0;
                }
                phase_x = saved_xq & 4095;
                continue;
            }
            int32_t old = origin;
            origin = add(origin, shear);
            x0 += sub(origin >> 16, old >> 16);
        }
    }
    return 1;
}

static int scenery_shadow(uint16_t *pixels, const uint8_t *p, const Ki2StageAsset *a,
                          unsigned museum) {
    if (!pixels || !p || !a) {
        return 0;
    }
    if (!p[0] || p[0x61] < 20 || (p[0x95] & 2)) {
        return 1;
    }
    if (p[0x55] != 16) {
        return 0;
    }
    if (museum) {
        if (p[0] != 0x29 || word(p + 0x98) || (p[0x24] != 2 && p[0x24] != 254)) {
            return 0;
        }
    } else if (p[0] == 0x29) {
        if (integer(p + 0x98) < 0 || (p[0x24] != 2 && p[0x24] != 254)) {
            return 0;
        }
    } else if (p[0] != 0x32 || byte(p[0x24]) < 0) {
        return 0;
    }
    const uint8_t *base = source(a, 0x886181f0, 4);
    if (!base) {
        return 0;
    }
    uint32_t group = linked_group(a, word(base), ki_fx_le16(p + 0x34));
    if (!group) {
        return 0;
    }
    const uint8_t *h = source(a, group, 8);
    unsigned frames = h[2], frame = p[0x14] ? p[0x14] : 1;
    if (frame > frames) {
        frame = frames;
    }
    if (!frame) {
        return 0;
    }
    uint32_t raw_address = 0, stop = 0;
    for (;;) {
        const uint8_t *entry = source(a, group + 4 + frame * 4, 8);
        if (!entry) {
            return 0;
        }
        raw_address = group + word(entry);
        stop = frame == frames ? group + word(h + 4) : group + word(entry + 4);
        if (raw_address != stop || frame == 1) {
            break;
        }
        --frame;
    }
    if (stop < 5 || stop - 5 <= raw_address + 8) {
        return 0;
    }
    const uint8_t *raw = source(a, raw_address, 8), *limit = source(a, stop - 5, 1);
    if (!raw || !limit) {
        return 0;
    }
    unsigned height = ki_fx_le16(raw + 6);
    uint64_t row = (uint64_t)raw_address + 8;
    if (height > 2048) {
        return 0;
    }
    for (unsigned i = 0; i < height; ++i) {
        if (row > UINT32_MAX) {
            return 0;
        }
        const uint8_t *r = source(a, (uint32_t)row, 1);
        if (!r || !*r || !source(a, (uint32_t)row, *r)) {
            return 0;
        }
        row += *r;
    }
    int32_t scale = integer(p + 0x70), sx = scale, sy = scale >> 1;
    if (ki_fx_le16(p + 0x58)) {
        sx = (int32_t)(((uint32_t)sx * ki_fx_le16(p + 0x58)) >> 12);
    }
    if (ki_fx_le16(p + 0x5a)) {
        sy = (int32_t)(((uint32_t)sy * ki_fx_le16(p + 0x5a)) >> 12);
    }
    if (sx <= 0 || sy <= 0) {
        return 1;
    }
    /* Destruction debris can approach the camera beyond16x, just as in the
     * ordinary body pass. Original02ad0..02af4 keeps the low32 product bits
     * before shifting12; the shadow must admit that same projected range. */
    if ((sx > 65536 || sy > 65536) && p[0] != 0x29) {
        return 0;
    }
    if (sx > 1048575 || sy > 1048575) {
        return 0;
    }
    uint32_t floor_scale = (word(p + 0x70) * 288u) >> 8;
    int32_t floor_y = add(integer(p + 0x6c), signed_word(word(p + 0x98) * floor_scale) >> 4);
    KiHitEffectVisual view = {signed_word((uint32_t)(integer(p + 0x68) >> 8) * 256),
                              signed_word((uint32_t)(floor_y >> 8) * 256),
                              sx,
                              sy,
                              byte(p[0x24]) < 0 ? -1 : 1,
                              0};
    int32_t shear = signed_word((uint32_t)sub(integer(p + 4) >> 8, 400) << 8);
    return castle_mask_sprite(pixels, &view, raw, limit, shear);
}

int ki2_scenery_castle_shadow(uint16_t pixels[76800], const uint8_t p[256],
                              const Ki2StageAsset *a) {
    return scenery_shadow(pixels, p, a, 0);
}

int ki2_scenery_museum_shadow(uint16_t pixels[76800], const uint8_t p[256],
                              const Ki2StageAsset *a) {
    return scenery_shadow(pixels, p, a, 1);
}

/* Raw grounded type30 mask for borrowed fighter art. The supplied Y scale is
 * already halved by02934; the raster's first/grounded sampler halves it again. */
int ki2_ground_mask_raw(uint16_t pixels[76800], int32_t x, int32_t y, unsigned sx, unsigned sy,
                        int facing, int32_t shear, const uint8_t *raw, size_t bytes) {
    if (!pixels || !raw || bytes < 9 || !sx || sy < 2 || sx > 65536 || sy > 65536 ||
        (facing != 1 && facing != -1) || x < -65536000 || x > 65536000 || y < -65536000 ||
        y > 65536000) {
        return 0;
    }
    unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    if (width > 2048 || height > 2048 || ox < -2048 || ox > 2048 || oy < -2048 || oy > 2048) {
        return 0;
    }
    size_t at = 8;
    for (unsigned row = 0; row < height; ++row) {
        if (at >= bytes || !raw[at] || raw[at] > bytes - at) {
            return 0;
        }
        size_t end = at + raw[at], p = at + 1;
        while (p < end) {
            if (end - p < 3 || raw[p + 2] > end - p - 3) {
                return 0;
            }
            p += 3 + raw[p + 2];
        }
        at = end;
    }
    KiHitEffectVisual view = {x, y, (int32_t)sx, (int32_t)sy, facing, 0};
    return castle_mask_sprite(pixels, &view, raw, raw + bytes - 5, shear);
}
