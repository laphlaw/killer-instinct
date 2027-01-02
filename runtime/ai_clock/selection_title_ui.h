#pragma once
#include "selection_title.h"

#if defined(KI_CASTLE_CLOCK) || defined(KI_CABINET_CLOCK)
#include "build/generated/cpu_ai_title_data.h"

/* Resume before the first observed input. A nonzero skip is the
 * separate Start edge used to dismiss the USA Free attract movie. */
static inline bool ki_selection_title_start(unsigned skip, KiSelectionPages *pages,
                                            KiCastleSelection *out, KiTitleInputs inputs,
                                            const uint8_t *banner, size_t banner_bytes,
                                            const uint8_t *ui, size_t ui_bytes,
                                            void (*observe)(const char *, uint64_t)) {
    if (!out || !banner || banner_bytes < 23 || memcmp(banner, "KICT", 4) ||
        castle_word(banner + 4) != 1 || castle_word(banner + 8) != banner_bytes ||
        castle_word(banner + 12) != 16 || !ui || ui_bytes < 18720 + 0xc4 || memcmp(ui, "KISU", 4) ||
        castle_word(ui + 8) != ui_bytes || castle_word(ui + 20) != 18720) {
        return false;
    }
    KiTitleClock t = {.state = skip ? ki_title_free_state : ki_title_idle_state,
                      .freeplay = skip != 0,
                      .shape = &ki_title_shape,
                      .fonts = {ui + 18720, ui_bytes - 18720},
                      .banner = banner + 16,
                      .banner_bytes = banner_bytes - 16,
                      .observe = observe};
    if (skip) {
        if (inputs.coin[0] || inputs.coin[1] || !ki_title_free_finish(&t, skip, inputs.start)) {
            return false;
        }
        *out = t.state;
    } else if (!ki_title_finish(out, &t, inputs)) {
        return false;
    }
    if (pages) {
        *pages = t.pages;
    }
    return true;
}

static inline bool ki_selection_title_pages(KiSelectionPages *pages, KiCastleSelection *out,
                                            KiTitleInputs inputs, const uint8_t *banner,
                                            size_t banner_bytes, const uint8_t *ui, size_t ui_bytes,
                                            void (*observe)(const char *, uint64_t)) {
    return ki_selection_title_start(0, pages, out, inputs, banner, banner_bytes, ui, ui_bytes,
                                    observe);
}

static inline bool ki_selection_title_ui(KiCastleSelection *out, KiTitleInputs inputs,
                                         const uint8_t *banner, size_t banner_bytes,
                                         const uint8_t *ui, size_t ui_bytes,
                                         void (*observe)(const char *, uint64_t)) {
    return ki_selection_title_pages(NULL, out, inputs, banner, banner_bytes, ui, ui_bytes, observe);
}
#endif
