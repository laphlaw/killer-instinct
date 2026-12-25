#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static inline unsigned row_field(const uint8_t *p) {
    return (unsigned)p[0] << 8 | p[1];
}

/* Inverse of pack_body_rows. Each span contains complete rows. Headers,
 * partial rows and padding travel in order with the literal color bytes. */
static inline bool ki_restore_body_rows(uint8_t *out, unsigned size, const uint8_t *src,
                                        unsigned bytes) {
    if (bytes < 6) {
        return false;
    }
    unsigned spans = row_field(src), rows = row_field(src + 2), runs = row_field(src + 4);
    unsigned header = 6 + 4 * spans;
    if (bytes != size + header || rows + 3 * runs > size) {
        return false;
    }
    const uint8_t *counts = src + header, *flags = counts + rows;
    const uint8_t *skips = flags + runs, *widths = skips + runs;
    const uint8_t *pixels = widths + runs;
    unsigned remaining = size - rows - 3 * runs;
    unsigned pos = 0, row = 0, run = 0, last_skip = 0, last_width = 0;
    for (unsigned i = 0; i < spans; ++i) {
        unsigned start = row_field(src + 6 + 4 * i), end = row_field(src + 8 + 4 * i);
        if (start < pos || start >= end || end > size || start - pos > remaining) {
            return false;
        }
        memcpy(out + pos, pixels, start - pos);
        remaining -= start - pos;
        pixels += start - pos;
        pos = start;
        while (pos < end) {
            if (row >= rows) {
                return false;
            }
            unsigned base = pos++, count = counts[row++];
            for (unsigned j = 0; j < count; ++j) {
                if (run >= runs) {
                    return false;
                }
                unsigned skip = skips[run], width = widths[run];
                if (!j) {
                    skip = last_skip = (skip + last_skip) & 255;
                    width = last_width = (width + last_width) & 255;
                }
                if (pos + 3 + width > end || width > remaining) {
                    return false;
                }
                out[pos++] = flags[run++];
                out[pos++] = skip;
                out[pos++] = width;
                memcpy(out + pos, pixels, width);
                remaining -= width;
                pixels += width;
                pos += width;
            }
            if (pos - base > 255) {
                return false;
            }
            out[base] = pos - base;
        }
    }
    if (row != rows || run != runs || remaining != size - pos) {
        return false;
    }
    memcpy(out + pos, pixels, size - pos);
    return true;
}
