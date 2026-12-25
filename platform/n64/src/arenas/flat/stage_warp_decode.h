#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { WARP_CONTEXTS = 8, WARP_SYMBOLS = 256, WARP_MAX_BITS = 20, WARP_LOOKAHEAD = 8 };

typedef struct {
    uint16_t prefix[1 << WARP_LOOKAHEAD];
    uint16_t count[WARP_MAX_BITS + 1], first_symbol[WARP_MAX_BITS + 1];
    uint32_t first_code[WARP_MAX_BITS + 1];
    uint8_t symbol[WARP_SYMBOLS];
    unsigned max_bits;
} KiWarpCode;

typedef struct {
    KiWarpCode context[WARP_CONTEXTS];
} KiWarpDecoder;

static bool warp_init(KiWarpDecoder *decoder, const uint8_t *lengths) {
    memset(decoder, 0, sizeof *decoder);
    for (unsigned i = 0; i < WARP_CONTEXTS; ++i, lengths += WARP_SYMBOLS) {
        KiWarpCode *table = &decoder->context[i];
        for (unsigned s = 0; s < WARP_SYMBOLS; ++s) {
            const unsigned length = lengths[s];
            if (!length) {
                continue;
            }
            if (length > WARP_MAX_BITS) {
                return false;
            }
            ++table->count[length];
            if (table->max_bits < length) {
                table->max_bits = length;
            }
        }
        if (!table->max_bits) {
            return false;
        }
        unsigned code = 0, symbol = 0;
        uint32_t next[WARP_MAX_BITS + 1];
        for (unsigned n = 1; n <= table->max_bits; ++n) {
            code = (code + table->count[n - 1]) << 1;
            if (code + table->count[n] > (1u << n)) {
                return false;
            }
            next[n] = table->first_code[n] = code;
            table->first_symbol[n] = symbol;
            symbol += table->count[n];
        }
        for (unsigned s = 0; s < WARP_SYMBOLS; ++s) {
            const unsigned length = lengths[s];
            if (!length) {
                continue;
            }
            const unsigned value = next[length]++;
            table->symbol[table->first_symbol[length] + value - table->first_code[length]] = s;
            if (length <= WARP_LOOKAHEAD) {
                const unsigned width = 1u << (WARP_LOOKAHEAD - length);
                const unsigned prefix = value * width;
                for (unsigned j = 0; j < width; ++j) {
                    table->prefix[prefix + j] = length << 8 | s;
                }
            }
        }
    }
    return true;
}

typedef struct {
    const uint8_t *next, *end;
    uint32_t buffer;
    unsigned available;
} KiWarpBits;

static inline int warp_symbol(KiWarpBits *bits, const KiWarpCode *table) {
    while (bits->available < WARP_LOOKAHEAD && bits->next < bits->end) {
        bits->buffer = bits->buffer << 8 | *bits->next++;
        bits->available += 8;
    }
    const unsigned prefix = bits->available >= WARP_LOOKAHEAD
                                ? bits->buffer >> (bits->available - WARP_LOOKAHEAD)
                                : bits->buffer << (WARP_LOOKAHEAD - bits->available);
    const unsigned entry = table->prefix[prefix & ((1u << WARP_LOOKAHEAD) - 1)];
    const unsigned used = entry >> 8;
    if (used) {
        if (used > bits->available) {
            return -1;
        }
        bits->available -= used;
        return entry & 255;
    }

    while (bits->available < table->max_bits && bits->next < bits->end) {
        bits->buffer = bits->buffer << 8 | *bits->next++;
        bits->available += 8;
    }
    for (unsigned n = WARP_LOOKAHEAD + 1; n <= table->max_bits && n <= bits->available; ++n) {
        const unsigned code = (bits->buffer >> (bits->available - n)) & ((1u << n) - 1);
        const unsigned index = code - table->first_code[n];
        if (index < table->count[n]) {
            bits->available -= n;
            return table->symbol[table->first_symbol[n] + index];
        }
    }
    return -1;
}

static bool warp_decode(const KiWarpDecoder *decoder, const uint8_t *packed, unsigned bytes,
                        uint8_t *out, unsigned raw) {
    KiWarpBits bits = {.next = packed, .end = packed + bytes};
    const KiWarpCode *code = decoder->context;
    uint8_t *end = out + raw;
    while (out < end) {
        const int y = warp_symbol(&bits, &code[0]);
        if (y < 0) {
            return false;
        }
        *out++ = y;
        if (y == 255) {
            if (out == end) {
                return true;
            }
            if (end - out != 1) {
                return false;
            }
            const int pad = warp_symbol(&bits, &code[1]);
            if (pad < 0) {
                return false;
            }
            *out = pad;
            return true;
        }
        if (y >= 240 || out == end) {
            return false;
        }
        const int count = warp_symbol(&bits, &code[1]);
        if (count < 0 || count > (end - out - 1) / 3) {
            return false;
        }
        *out++ = count;
        for (int i = 0; i < count; ++i) {
            const int lead = warp_symbol(&bits, &code[2]);
            if (lead < 0) {
                return false;
            }
            const unsigned tail = (lead & 128) ? 5 : 2;
            const unsigned room = end - out;
            if (room <= tail) {
                return false;
            }
            *out++ = lead;
            for (unsigned field = 0; field < tail; ++field) {
                const int value = warp_symbol(&bits, &code[3 + field]);
                if (value < 0) {
                    return false;
                }
                *out++ = value;
            }
        }
    }
    return false;
}
