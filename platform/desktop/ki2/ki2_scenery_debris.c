#include "ki2_scenery_debris.h"
#include "ki2_stages.h"
#include <string.h>

static uint32_t word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t signed32(uint32_t u) {
    int32_t x;
    memcpy(&x, &u, 4);
    return x;
}

static int32_t integer(const uint8_t *p) {
    return signed32(word(p));
}

static int half(const uint8_t *p) {
    unsigned u = p[0] | (unsigned)p[1] << 8;
    return u < 32768 ? (int)u : (int)u - 65536;
}

static unsigned uhalf(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

static void put(uint8_t *p, uint32_t x) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(x >> (i * 8));
    }
}

static void phalf(uint8_t *p, int32_t x) {
    p[0] = (uint8_t)x;
    p[1] = (uint8_t)((uint32_t)x >> 8);
}

static int32_t add(int32_t a, int32_t b) {
    return signed32((uint32_t)a + (uint32_t)b);
}

static int32_t sub(int32_t a, int32_t b) {
    return signed32((uint32_t)a - (uint32_t)b);
}

static int32_t mul(int32_t a, int32_t b) {
    return signed32((uint32_t)a * (uint32_t)b);
}

int ki2_scenery_debris_asset_open(Ki2SceneryDebrisAsset *out, const uint8_t *b, size_t n) {
    if (!out || !b || n != 312 || memcmp(b, "K2SD", 4) || word(b + 4) != 1 || word(b + 8) != n ||
        word(b + 12) != 216 || word(b + 16) != 64 || word(b + 20) || word(b + 24) || word(b + 28)) {
        return 0;
    }
    *out = (Ki2SceneryDebrisAsset){{b + 32, 216, 0x88007d80, {0}}, b + 248};
    return 1;
}

void ki2_scenery_debris_rotate(const Ki2SceneryDebrisAsset *a, int32_t angle, int32_t forward,
                               int32_t sideways, int32_t out[2]) {
    unsigned i = (uint32_t)angle & 63;
    int32_t x = a->sine[i], z = a->sine[i ^ 63], tmp;
    if (angle >= 192) {
        tmp = x;
        x = z;
        z = -tmp;
    } else if (angle >= 128) {
        x = -x;
        z = -z;
    } else if (angle >= 64) {
        tmp = x;
        x = -z;
        z = tmp;
    }
    out[0] = add(mul(forward, x), mul(sideways, z)) >> 8;
    out[1] = sub(mul(sideways, x), mul(forward, z)) >> 8;
}

int ki2_scenery_debris_spawn(Ki2SceneryProps *s, const Ki2SceneryPropAsset *p,
                             const Ki2SceneryDebrisAsset *a, unsigned parent, uint32_t address,
                             int count, int32_t elevation, int32_t angle, uint32_t rate,
                             Ki2SceneryRandom random, void *context) {
    if (!s || !p || !a || !random || parent >= 40 || count < 0 || count > 38 ||
        address < 0x88007d80 || address > 0x88007e40 || (address - 0x88007d80) % 24) {
        return 0;
    }
    const uint8_t *t = a->templates.data + (address - 0x88007d80);
    do {
        uint8_t scratch[KI2_SCENERY_ACTOR_BYTES];
        uint8_t *n = ki2_scenery_birth_record(s, scratch);
        uint32_t position[3];
        for (unsigned j = 0; j < 3; ++j) {
            position[j] = word(s->actor[parent] + 4 + j * 4);
        }
        memset(n, 0, 256);
        n[0] = 0x29;
        for (unsigned j = 0; j < 3; ++j) {
            put(n + 4 + j * 4, position[j]);
        }
        put(n + 12, (uint32_t)add(integer(n + 12), elevation));
        n[0x55] = 16;
        put(n + 0x40, rate);
        uint32_t r = random(context);
        unsigned variant = r & 3;
        n[0x8c] = t[variant];
        phalf(n + 0x84, (r & 255) + 0x120);
        phalf(n + 0x86, 3);
        r = random(context);
        unsigned velocity = ((t[16 + variant] & r) << 1) + (t[8 + variant] << 4);
        phalf(n + 16, (int32_t)velocity);
        n[0x24] = (uint8_t)((velocity & 4) - 2);
        put(n + 0x3c, 48);
        n[0x61] = 48;
        put(n + 0x40, rate);
        put(n + 0x4c, rate);
        n[0x63] = (uint8_t)count;
        unsigned scale = (t[20 + variant] & 127) << 8;
        phalf(n + 0x58, (int32_t)scale);
        phalf(n + 0x5a, (int32_t)scale);
        unsigned animation_variant = (unsigned)count;
        if (count) {
            animation_variant = (unsigned)count - 1;
            if (!(t[20 + variant] & 128)) {
                unsigned guard = 0;
                do {
                    if (++guard > 65536) {
                        return 0;
                    }
                    animation_variant = random(context) & 3;
                } while (animation_variant == 3);
            }
        }
        unsigned sequence = t[4 + variant];
        if (sequence != 116) {
            sequence += animation_variant;
        }
        if (!ki2_scenery_prop_sequence_init(n, p, sequence)) {
            return 0;
        }
        r = random(context);
        int32_t heading;
        if (!count) {
            heading = (int32_t)(r & 255);
        } else {
            heading = add((int32_t)(r & 31), angle);
            if (s->slot == KI2_STAGE_STONEHENGE) {
                heading = add(heading, 16);
                if (integer(n + 4) < 0x3000) {
                    heading = sub(heading, 80);
                }
            } else if (s->slot) {
                heading &= 127;
            }
        }
        int32_t vector[2];
        ki2_scenery_debris_rotate(a, heading, t[12 + variant] << 4, 0, vector);
        phalf(n + 0x7c, vector[0]);
        phalf(n + 0x80, vector[1]);
        angle = add(angle, 48);
    } while (--count > 0);
    return 1;
}

void ki2_scenery_debris_vertical(uint8_t p[256]) {
    int32_t rate = half(p + 0x40),
            velocity = sub(signed32(word(p + 16) << 8), mul(half(p + 0x3c), rate));
    put(p + 16, (uint32_t)(velocity >> 8));
    int32_t height = add(signed32(word(p + 12) << 8), mul(velocity, rate) >> 8);
    put(p + 12, (uint32_t)(height >> 8));
}

void ki2_scenery_debris_horizontal(uint8_t p[256], int32_t delta[2]) {
    int32_t speed = half(p + 0x7e);
    if (!speed) {
        speed = (int32_t)uhalf(p + 0x84);
        if (!speed) {
            return;
        }
        speed = mul(speed, (int32_t)uhalf(p + 0x40)) >> 8;
    }
    phalf(p + 0x7e, 0);
    delta[0] = mul(speed, half(p + 0x7c)) >> 8;
    put(p + 4, (uint32_t)add(integer(p + 4), delta[0]));
    delta[1] = mul(speed, half(p + 0x80)) >> 8;
    put(p + 8, (uint32_t)add(integer(p + 8), delta[1]));
    int32_t slow = mul((int32_t)uhalf(p + 0x40), (int32_t)uhalf(p + 0x86)) >> 8;
    speed = sub((int32_t)uhalf(p + 0x84), slow);
    if (speed <= 0) {
        speed = 0;
    }
    phalf(p + 0x84, speed);
}
