#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Original selection artwork component. BGR555 buffers, before host conversion.
 * This does not implement selection state, carousel motion or menu acceptance. */
typedef struct {
    const uint8_t *bytes;
    size_t size;
} KiSelectionArt;

int ki_selection_art_init(KiSelectionArt *, const void *, size_t);
void ki_selection_art_background(const KiSelectionArt *, uint16_t *pixels);

/* Highlight a menu row between left (inclusive) and right (exclusive). */
static inline void ki_selection_menu_highlight(uint16_t *pixels, unsigned y, unsigned left,
                                               unsigned right, bool rgba) {
    const uint16_t leading = rgba ? 0xfd01 : 0x029f;
    const uint16_t fill = rgba ? 0x2951 : 0x20a5;
    for (unsigned row = y - 4; row < y + 12; ++row) {
        for (unsigned x = left; x < right; ++x) {
            pixels[row * 320 + x] = x < left + 3 ? leading : fill;
        }
    }
}

void ki_selection_art_portrait(const KiSelectionArt *, uint16_t *pixels, unsigned index, int opaque,
                               int x, int y);
/* Original23b48 Rareware emblem, saturating BGR555 addition at20,188. */
void ki_selection_art_logo(const KiSelectionArt *, uint16_t *pixels);
void ki_selection_art_logo_rgba(const KiSelectionArt *, uint16_t *pixels);
