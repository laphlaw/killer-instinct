#include "combo_labels.h"
#include "combo_presentation.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned be16(const uint8_t *p) {
    return (unsigned)p[0] * 256 + p[1];
}

void ki_combo_labels_free(KiComboLabels *labels) {
    if (!labels) {
        return;
    }
    for (unsigned i = 0; i < 2; ++i) {
        free(labels->data[i]);
    }
    memset(labels, 0, sizeof(*labels));
}

int ki_combo_labels_load(KiComboLabels *labels, const char *crazy, const char *godlike) {
    if (!labels || !crazy || !godlike) {
        return 0;
    }
    KiComboLabels next = {0};
    const char *paths[] = {crazy, godlike};
    for (unsigned i = 0; i < 2; ++i) {
        FILE *f = fopen(paths[i], "rb");
        if (!f) {
            goto invalid;
        }
        uint8_t header[8];
        if (fread(header, 1, 8, f) != 8 || memcmp(header, "KICL", 4)) {
            fclose(f);
            goto invalid;
        }
        unsigned w = be16(header + 4), h = be16(header + 6);
        if (!w || w > 150 || !h || h > 32) {
            fclose(f);
            goto invalid;
        }
        next.width[i] = w;
        next.height[i] = h;
        size_t bytes = w * h * 3;
        next.data[i] = malloc(bytes);
        if (!next.data[i] || fread(next.data[i], 1, bytes, f) != bytes || fgetc(f) != EOF) {
            fclose(f);
            goto invalid;
        }
        fclose(f);
        for (unsigned n = 0; n < w * h; ++n) {
            if (next.data[i][n * 3] & 128 || next.data[i][n * 3 + 2] > 4) {
                goto invalid;
            }
        }
    }
    ki_combo_labels_free(labels);
    *labels = next;
    return 1;
invalid:
    ki_combo_labels_free(&next);
    return 0;
}

static uint16_t rgba(unsigned c) {
    return ((c & 31) << 11) | ((c & 992) << 1) | ((c >> 9) & 62) | 1;
}

static uint16_t mix(unsigned s, unsigned d, unsigned a) {
    if (a == 1) {
        return ((s & 0xe738) >> 2) + d - ((d & 0xe738) >> 2);
    }
    if (a == 2) {
        return (((s & 0xf7bc) + (d & 0xf7bc)) >> 1) | 1;
    }
    if (a == 3) {
        return s - ((s & 0xe738) >> 2) + ((d & 0xe738) >> 2);
    }
    return s;
}

int ki_combo_labels_draw(KiSurface *frame, const KiAnnouncerState *state, unsigned side, int x,
                         int y_q8, int scale, void *context) {
    KiComboLabels *labels = context;
    if (!labels || side > 1 || state->count[side] >= 100) {
        return 0;
    }
    KiComboRating rating = ki_combo_rating(state->count[side], state->ultra_mode != 0);
    if (rating == KI_COMBO_ULTRA) {
        ki_hud_combo_rating_draw(frame, 12, x, y_q8, scale);
        return 1;
    }
    if (rating != KI_COMBO_CRAZY && rating != KI_COMBO_GODLIKE) {
        return 0;
    }
    unsigned id = rating == KI_COMBO_GODLIKE;
    if (!labels->data[id]) {
        return 0;
    }
    if (scale <= 0) {
        return 1;
    }
    unsigned w = labels->width[id], h = labels->height[id];
    uint16_t *p = ki_cpu_address(frame->buffer);
    int dw = (w * scale + 4095) / 4096, dh = (h * scale + 4095) / 4096;
    int left = x - (int)(w / 2) * scale / 4096, top = y_q8 / 256 + (6 - (int)h) * scale / 4096;
    for (int dy = 0; dy < dh; ++dy) {
        int yy = top + dy;
        if ((unsigned)yy >= 240) {
            continue;
        }
        unsigned sy = (unsigned)dy * 4096 / (unsigned)scale;
        if (sy >= h) {
            sy = h - 1;
        }
        for (int dx = 0; dx < dw; ++dx) {
            int xx = left + dx;
            if ((unsigned)xx >= 320) {
                continue;
            }
            unsigned sx = (unsigned)dx * 4096 / (unsigned)scale;
            if (sx >= w) {
                sx = w - 1;
            }
            const uint8_t *pixel = labels->data[id] + (sy * w + sx) * 3;
            if (pixel[2]) {
                p[yy * 320 + xx] = mix(rgba(be16(pixel)), p[yy * 320 + xx], pixel[2]);
            }
        }
    }
    return 1;
}
