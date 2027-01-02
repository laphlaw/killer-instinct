#pragma once
#include "selection_title.h"

#if defined(KI_CASTLE_CLOCK) || defined(KI_CABINET_CLOCK)
#include "build/generated/cpu_ai_title_data.h"

/* Resume after the first decode. The two borrowed assets need only
 * remain valid for this call. The observer starts with the idle loop. */
static inline bool ki_selection_title_pages(KiSelectionPages *pages, KiCastleSelection *out,
                                            KiTitleInputs inputs, const uint8_t *banner,
                                            size_t banner_bytes, const uint8_t *ui, size_t ui_bytes,
                                            void (*observe)(const char *, uint64_t)) {
    if (!banner || banner_bytes < 23 || memcmp(banner, "KICT", 4) || castle_word(banner + 4) != 1 ||
        castle_word(banner + 8) != banner_bytes || castle_word(banner + 12) != 16 || !ui ||
        ui_bytes < 18720 + 0xc4 || memcmp(ui, "KISU", 4) || castle_word(ui + 8) != ui_bytes ||
        castle_word(ui + 20) != 18720) {
        return false;
    }
    KiTitleClock t = {.state = ki_title_idle_state,
                      .shape = &ki_title_shape,
                      .fonts = {ui + 18720, ui_bytes - 18720},
                      .banner = banner + 16,
                      .banner_bytes = banner_bytes - 16,
                      .observe = observe};
    if (!ki_title_finish(out, &t, inputs)) {
        return false;
    }
    if (pages) {
        *pages = t.pages;
    }
    return true;
}

static inline bool ki_selection_title_ui(KiCastleSelection *out, KiTitleInputs inputs,
                                         const uint8_t *banner, size_t banner_bytes,
                                         const uint8_t *ui, size_t ui_bytes,
                                         void (*observe)(const char *, uint64_t)) {
    return ki_selection_title_pages(NULL, out, inputs, banner, banner_bytes, ui, ui_bytes, observe);
}
#endif
