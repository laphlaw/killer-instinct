#include "ki2_stage.h"
#include "ki2_stages.h"
#include <stdlib.h>
#include <string.h>

enum { ROW = 640, FRAME = ROW * 240, PREFIX = ROW * 8, WORK = PREFIX + ROW * 252 };

typedef struct {
    const Ki2StageAsset *asset;
    Ki2StageState state;
    uint8_t *work;
    int ok, source_row, output_row, rle_row, skip_copy;
    uint32_t rle;
    uint16_t palette[16];
} Draw;

static unsigned le16(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

static uint32_t le32(const uint8_t *p) {
    return le16(p) | (uint32_t)le16(p + 2) << 16;
}

static uint64_t le64(const uint8_t *p) {
    return le32(p) | (uint64_t)le32(p + 4) << 32;
}

static void put16(uint8_t *p, unsigned n) {
    p[0] = n;
    p[1] = n >> 8;
}

static void put64(uint8_t *p, uint64_t n) {
    for (unsigned i = 0; i < 8; ++i) {
        p[i] = n >> (i * 8);
    }
}

int ki2_stage_asset_open(Ki2StageAsset *a, const uint8_t *cache, size_t bytes, unsigned *slot,
                         unsigned *mode, unsigned *divisor) {
    static const uint8_t thresholds[8] = {0, 13, 28, 42, 56, 70, 85, 99};
    static const unsigned slots[] = {KI2_STAGE_CASTLE, KI2_STAGE_JUNGLE, KI2_STAGE_SPACESHIP,
                                     KI2_STAGE_MUSEUM, KI2_STAGE_BRIDGE, KI2_STAGE_STONEHENGE,
                                     KI2_STAGE_SHIP,   KI2_STAGE_STREET},
                          modes[] = {3, 0, 0, 2, 0, 1, 4, 0};
    static const unsigned divisors[] = {230, 170, 270, 270, 420, 260, 160, 260};
    const uint8_t *b = cache;
    if (!a || !slot || !mode || !divisor || !b || bytes != 64 + 3808 * 512 ||
        memcmp(b, "KI2S", 4) || le32(b + 4) != 1 || le32(b + 8) != bytes ||
        le32(b + 24) != 0x88618000 || le32(b + 28) != 3808 * 512 || le32(b + 32) != 784 ||
        memcmp(b + 36, thresholds, 8) || le32(b + 44) != 320 || le32(b + 48) != 240 ||
        le32(b + 52) || le32(b + 56) || le32(b + 60)) {
        return 0;
    }
    unsigned index = 0;
    while (index < 8 && slots[index] != le32(b + 12)) {
        ++index;
    }
    if (index == 8 || le32(b + 16) != modes[index] || le32(b + 20) != divisors[index]) {
        return 0;
    }
    Ki2StageAsset next = {.data = b + 64, .bytes = bytes - 64, .address = 0x88618000};
    memcpy(next.key_thresholds, thresholds, 8);
    /* Coarse/motion/key roots consumed by this format must lie inside the
     * immutable payload. Other inactive animation table words may be padding. */
    for (unsigned table = 0; table < 2; ++table) {
        for (unsigned i = 0; i < 99; ++i) {
            uint32_t p = le32(next.data + table * 512 + i * 4);
            if (p < next.address || (uint64_t)p - next.address >= next.bytes) {
                return 0;
            }
        }
    }
    for (unsigned i = 0; i < 8; ++i) {
        uint32_t p = le32(next.data + 0x400 + i * 4);
        if (p < next.address || (uint64_t)p - next.address + 2 > next.bytes) {
            return 0;
        }
    }
    *a = next;
    *slot = slots[index];
    *mode = modes[index];
    *divisor = divisors[index];
    return 1;
}

static const uint8_t *asset(Draw *d, uint32_t address, size_t count) {
    uint64_t offset = (uint64_t)address - d->asset->address;
    if (address < d->asset->address || offset + count > d->asset->bytes) {
        d->ok = 0;
        return NULL;
    }
    return d->asset->data + (size_t)offset;
}

static uint8_t a8(Draw *d, uint32_t p) {
    const uint8_t *b = asset(d, p, 1);
    return b ? *b : 0;
}

static int a16(Draw *d, uint32_t p) {
    const uint8_t *b = asset(d, p, 2);
    return b ? (int16_t)le16(b) : 0;
}

static uint32_t a32(Draw *d, uint32_t p) {
    const uint8_t *b = asset(d, p, 4);
    return b ? le32(b) : 0;
}

static uint8_t *work(Draw *d, int p, size_t n) {
    if (p < 0 || (size_t)p + n > WORK) {
        d->ok = 0;
        return NULL;
    }
    return d->work + p;
}

static void zero(Draw *d, int p, size_t n) {
    uint8_t *b = work(d, p, n);
    if (b) {
        memset(b, 0, n);
    }
}

static void copy_asset(Draw *d, int dest, uint32_t source, unsigned n) {
    unsigned count = (n & ~7u) + 8;
    uint8_t *out = work(d, dest, count);
    const uint8_t *in = asset(d, source, count);
    if (out && in) {
        memcpy(out, in, count);
    }
}

static void copy_work(Draw *d, int dest, int source, unsigned n) {
    unsigned count = (n & ~7u) + 8;
    for (unsigned i = 0; d->ok && i < count; i += 8) {
        uint8_t *out = work(d, dest + (int)i, 8), *in = work(d, source + (int)i, 8);
        if (out && in) {
            put64(out, le64(in));
        }
    }
}

static void seam(Draw *d, int p) {
    uint8_t *b = work(d, p, 4);
    if (b) {
        put16(b, ((le16(b) >> 1) & 0x3def) + ((le16(b + 2) >> 1) & 0x3def));
    }
}

void ki2_stage_state_init(Ki2StageState *s, unsigned mode) {
    memset(s, 0, sizeof *s);
    if (mode == 3) {
        s->mode3 = 1;
    } else if (mode == 4) {
        s->mode4 = 1;
    } else {
        s->animation_kind = (uint8_t)mode;
    }
}

static void animation_begin(Draw *d) {
    unsigned cycle = d->state.animation_kind == 2 ? 98 : 100, shift = 1;
    d->rle_row = -2;
    if (d->state.mode4) {
        cycle = 196;
        shift = 2;
        d->rle_row = 0;
    }
    unsigned phase = d->state.animation_phase + 1;
    if (phase == cycle) {
        phase = 0;
    }
    d->state.animation_phase = (uint8_t)phase;
    uint32_t table = 0x88618420u + (d->state.mode4 ? 4 : 0);
    d->rle = a32(d, table + 4 + (phase >> shift) * 4);
    uint32_t pal = a32(d, table);
    for (unsigned i = 0; i < 16; ++i) {
        d->palette[i] = (uint16_t)a16(d, pal + i * 2);
    }
}

static void animation_row(Draw *d, int dest) {
    int row = d->rle_row;
    if (d->state.animation_kind == 2 && row >= 70) {
        d->rle_row = (int8_t)(row + 1);
        zero(d, dest, ROW);
        return;
    }
    if ((d->state.mode4 && row == 40) || row == 120) {
        return;
    }
    d->rle_row = (int8_t)(row + 1);
    if (d->rle_row <= 0) {
        zero(d, dest, ROW);
        return;
    }
    unsigned x = 0;
    while (d->ok && x < 320) {
        unsigned c = a8(d, d->rle++), n = (c & 15) + 1;
        if (x + n > 320) {
            d->ok = 0;
            break;
        }
        uint16_t color = d->palette[c >> 4];
        unsigned bytes = n * 2, count = (bytes & ~7u) + 8;
        uint8_t *out = work(d, dest + (int)x * 2, count);
        if (out) {
            for (unsigned i = 0; i < count; i += 2) {
                put16(out + i, color);
            }
        }
        x += n;
    }
}

/* One row's control commands: copies from the two key sources, animated
 * spans and their seams. */
static void row_commands(Draw *d, uint32_t *control, uint32_t p0, uint32_t p1, int dest,
                         int animated, uint32_t anim, unsigned edges[320], unsigned *edge_count) {
    unsigned x = 0, commands = 0;
    while (d->ok && x < 320) {
        if (++commands > 4096) {
            d->ok = 0;
            break;
        }
        unsigned c = a8(d, (*control)++), n = 4;
        int special = 0;
        if (c & 64) {
            unsigned v = a8(d, (*control)++);
            if (v & 128) {
                if (c & 128) {
                    int skip = (int)(((c & 15) << 7) | (v & 127));
                    if (c & 16) {
                        skip = -skip;
                    }
                    if (c & 32) {
                        p1 += (uint32_t)(skip * 2);
                    } else {
                        p0 += (uint32_t)(skip * 2);
                    }
                    continue;
                }
                special = 1;
                n = ((c & 3) << 7) | (v & 127);
            } else {
                n = v;
            }
        }
        if (!n || x + n > 320) {
            d->ok = 0;
            break;
        }
        int out = dest + (int)x * 2;
        if (!special) {
            uint32_t source =
                (c & 128) ? p1 + (uint32_t)(((int)(c & 63) - 64) * 2) : p0 + (c & 63) * 2;
            copy_asset(d, out, source, n * 2);
        } else {
            int shift = 0;
            if (!(d->state.mode4 && d->source_row >= 102)) {
                int denom = d->source_row + 110;
                int32_t numerator = (int32_t)(d->state.draw_counter << 4);
                /* VR4300 signed DIV has defined LO on divide-by-zero;
                 * preserve it and avoid host signed-overflow arithmetic. */
                int32_t quotient =
                    denom ? (int32_t)((int64_t)numerator / denom) : (numerator < 0 ? 1 : -1);
                shift = quotient % 320;
            }
            if (!d->skip_copy) {
                if (animated) {
                    copy_work(d, out, out + 1280, n * 2);
                } else {
                    copy_asset(d, out, anim + x * 2 + (unsigned)shift * 2, n * 2);
                }
            }
            unsigned parity = (d->output_row & 1) ? 2 : 1;
            int edge = out;
            if ((c >> 2) & parity) {
                uint8_t *b = work(d, edge - 2, 4);
                if (b) {
                    put16(b, le16(b + 2));
                }
                edge -= 2;
            }
            seam(d, edge - 2);
            if ((c >> 4) & parity) {
                if (*edge_count >= 320) {
                    d->ok = 0;
                    break;
                }
                edges[(*edge_count)++] = x + n;
            }
        }
        x += n;
        p0 += n * 2;
        p1 += n * 2;
    }
}

/* The right edges that animated spans marked in this row. */
static void row_edges(Draw *d, int dest, const unsigned edges[320], unsigned edge_count) {
    for (unsigned i = 0; d->ok && i < edge_count; ++i) {
        int edge = dest + (int)edges[i] * 2;
        uint8_t *b = work(d, edge - 2, 4);
        if (b) {
            put16(b + 2, le16(b));
        }
        seam(d, edge - 2);
    }
}

/* One row's motion commands: shift spans of the new row into the previous one,
 * averaging odd half-pixel shifts. */
static void row_shift(Draw *d, uint32_t *motion, const unsigned lookup[16], int dest) {
    unsigned mx = 0;
    while (d->ok && mx < 312) {
        unsigned m = a8(d, (*motion)++), n = a8(d, (*motion)++);
        if (m >= 16 || !n || mx + n > 320) {
            d->ok = 0;
            break;
        }
        unsigned delta = lookup[m], count = (n * 2 & ~7u) + 8;
        int source = dest + (int)mx * 2 + (int)(delta & ~1u), out = dest - ROW + (int)mx * 2;
        for (unsigned i = 0; d->ok && i < count; i += 8) {
            uint8_t *p = work(d, source + (int)i, delta & 1 ? 10 : 8),
                    *q = work(d, out + (int)i, 8);
            if (p && q) {
                uint64_t v = le64(p);
                if (delta & 1) {
                    v = (((v + UINT64_C(0x0421042104210421)) & UINT64_C(0x7bde7bde7bde7bde)) +
                         (le64(p + 2) & UINT64_C(0x7bde7bde7bde7bde))) >>
                        1;
                }
                put64(q, v);
            }
        }
        mx += n;
    }
}

int ki2_stage_draw(const Ki2StageAsset *a, Ki2StageState *s, unsigned scroll, int vertical,
                   int shake, uint8_t frame[320 * 240 * 2]) {
    if (!a || !s || !frame || vertical < -7 || vertical > 7 || shake < -128 || shake > 127 ||
        s->mode3 > 1 || s->mode4 > 1 || s->animation_kind > 2) {
        return 0;
    }
    Draw d = {.asset = a, .state = *s, .ok = 1};
    d.work = calloc(1, WORK);
    if (!d.work) {
        return 0;
    }
    memcpy(d.work + PREFIX, frame, FRAME);
    if (scroll > 784) {
        scroll = 784;
    }
    unsigned coarse = scroll >> 3, fraction = scroll & 7, key = 0;
    while (key + 1 < 8 && coarse >= a->key_thresholds[key + 1]) {
        ++key;
    }
    if (key >= 7) {
        free(d.work);
        return 0;
    }
    uint32_t control = a32(&d, 0x88618000 + coarse * 4), motion = a32(&d, 0x88618200 + coarse * 4);
    uint32_t src0 = a32(&d, 0x88618400 + key * 4), src1 = a32(&d, 0x88618404 + key * 4);
    uint32_t anim = a32(&d, 0x88618420) + 8;
    ++d.state.draw_counter;
    if (d.state.mode3) {
        d.state.draw_counter = 0;
    }
    if (d.state.mode4 || d.state.animation_kind) {
        animation_begin(&d);
    }
    if (d.state.mode4) {
        d.source_row = -shake;
        if (d.source_row > 0) {
            anim += (unsigned)d.source_row * ROW;
        }
    }
    unsigned lookup[16];
    for (unsigned i = 0; i < 16; ++i) {
        int q = (int)(i * fraction) - 2;
        lookup[i] = q < 0 ? 0 : (unsigned)q >> 2;
    }
    int dest = PREFIX + vertical * ROW + ROW;
    if (vertical > 0) {
        zero(&d, PREFIX, (size_t)vertical * ROW);
    }
    for (unsigned y = 0; d.ok && y < 240; ++y) {
        uint32_t row_control = control, row_motion = motion;
        int n0 = a16(&d, src0), n1 = a16(&d, src1);
        if (n0 < 2 || n1 < 2) {
            d.ok = 0;
            break;
        }
        uint32_t p0 = src0 + 2, p1 = src1 + 2;
        src0 += n0;
        src1 += n1;
        int animated = (d.state.mode4 && d.source_row >= 122) || d.state.animation_kind;
        d.skip_copy = 0;
        if (animated) {
            d.skip_copy = n0 == 2 && n1 == 2;
            animation_row(&d, dest + (d.skip_copy ? 0 : 1280));
        }
        unsigned edges[320], edge_count = 0;
        row_commands(&d, &control, p0, p1, dest, animated, anim, edges, &edge_count);
        row_edges(&d, dest, edges, edge_count);
        row_shift(&d, &motion, lookup, dest);
        zero(&d, dest - 16, 16);
        if (!(y & 1)) {
            control = row_control;
            motion = row_motion;
        }
        ++d.output_row;
        ++d.source_row;
        if (d.source_row > 0) {
            anim += d.state.mode3 ? 320 : 640;
        }
        dest += ROW;
    }
    zero(&d, PREFIX + FRAME - 1280, 1280);
    if (d.ok) {
        memcpy(frame, d.work + PREFIX, FRAME);
        *s = d.state;
    }
    free(d.work);
    return d.ok;
}
