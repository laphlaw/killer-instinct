#pragma once

/* The cart presents predecoded portraits. The private hook builder walks
 * the source KIMV decoder and retains just instruction boundaries near
 * supported deadlines. Missing regions must not become label work. */
unsigned ki_movie_portrait_boundary(const KiPortraitWork *work, const uint8_t *bank, size_t bytes,
                                    unsigned side, unsigned frame, unsigned due) {
    if (work != &cold_pair || bank || bytes || side > 1 || frame >= KI_PORTRAIT_FRAMES ||
        due >= 1u << 23) {
        ki_n64_fatal("Invalid portrait clock request");
    }
    unsigned key = ((KI_PORTRAIT_FRAMES * side + frame) << 23) | due;
    for (unsigned i = 0; i < sizeof cold_spans / sizeof cold_spans[0]; ++i) {
        const unsigned offset = key - cold_spans[i].key;
        const unsigned size = cold_spans[i].length;
        if (key < cold_spans[i].key || offset + 64 >= size * 8) {
            continue;
        }
        const uint8_t *mask = cold_mask + cold_spans[i].start;
        for (unsigned at = offset + 1; at <= offset + 64; ++at) {
            if (mask[at / 8] & (1u << (at % 8))) {
                return due + (at - offset);
            }
        }
        /* The tile loop is over. The shared clock checks the label. */
        return 0;
    }
    ki_n64_fatal("Missing portrait clock span");
    return 0;
}

/* Simulate the cabinet inputs before the stage evicts the selection UI.
 * The title plane has room after the compressed banner for the transient
 * movie history. No trace, clock phase or CPU data enters the hook. */
static bool cold_selection(KiCastleSelection *initial, unsigned *prompt) {
    enum { capacity = 320 * 240 * 2 };

    uint8_t *banner = (void *)frontend.records_scratch;
    const uint8_t *ui = frontend.ui;
    int n = 0;
    if (!banner || !ui || !ki_n64_asset_load_into("/cabinet-title.bin", banner, capacity, &n) ||
        n <= 0 || (unsigned)n + 7 + sizeof(KiCastleMoviePass) * KI_PORTRAIT_FRAMES > capacity) {
        return false;
    }
    size_t bytes = castle_word(ui + 8);
    KiCastleMoviePass *history = (void *)(banner + ((n + 7) & ~7));
    KiTitleInputs input = {{0, 0}, 800};
    KiSelectionPages pages;
    unsigned passes;
    KiCastlePortrait final = {0};
    if (bytes > frontend.bank_bytes ||
        !ki_selection_title_start(700, &pages, initial, input, banner, n, ui, bytes, NULL) ||
        !ki_selection_load_pages(pages, initial, input.start, KI_CANYON_COLD_CONFIRM, ui, bytes,
                                 &passes, NULL) ||
        !ki_castle_movie_history(&pages, &final, initial, passes, &cold_pair, NULL, 0, ui, bytes,
                                 -1, history)) {
        return false;
    }
    *prompt = final.prompt;
    return true;
}
