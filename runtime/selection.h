#pragma once
#include "selection_art.h"
#include "session.h"

/* Native presentation state, separate from canonical combat/checkpoint state.
 * Source artwork/positions, provisional native menu navigation policy. */
typedef struct {
    KiSelectionArt art;
    const uint8_t *data, *metadata, *bank, *palettes;
    unsigned bank_size, characters[2], animation[2];
    int carousel[2];
    unsigned unused; /* Was the optional-Eyedol flag; the N64 checks this layout. */
    unsigned variants[2], confirmed[2], confirm_ticks[2];
} KiSelection;

int ki_selection_init(KiSelection *, const void *art, size_t art_size, const void *ui,
                      size_t ui_size);
void ki_selection_step(KiSelection *, const KiSession *);
/* Offset within the UI file of backdrop flashes unused by the ladder. */
size_t ki_selection_flash_offset(const KiSelection *);
/* Ladder actors keep turning after selection confirmation. */
void ki_selection_ladder_step(KiSelection *, const unsigned characters[2]);
void ki_selection_draw(KiSelection *, uint16_t *bgr);

/* Original2bee4: independent presentation owner; drawing never advances it.
 * Host seed remains independent of the session/ladder random stream. */
typedef struct {
    uint32_t rng;
    int phase, countdown, variant;
    unsigned frame;
} KiSelectionBackdrop;

void ki_selection_backdrop_step(KiSelectionBackdrop *);
void ki_selection_backdrop_draw(const KiSelection *, uint16_t *, unsigned frame);
/* Draw the selection actors, names and carousel over a complete BGR backdrop. */
void ki_selection_side_overlay(KiSelection *, uint16_t *, unsigned player_count,
                               unsigned human_side);
void ki_selection_draw_overlay(KiSelection *, uint16_t *);
/* Original2c154: WELCOME over each side that still has welcome ticks. */
void ki_selection_welcome(KiSelection *, uint16_t *, const unsigned ticks[2]);
void ki_selection_draw_frame(KiSelection *, uint16_t *, unsigned background_frame,
                             unsigned player_count);
void ki_selection_ladder_draw_frame(KiSelection *, uint16_t *, const unsigned opponents[11],
                                    unsigned bout, int scroll, unsigned background_frame);
/* Exposed source-bound primitives for original buffer comparisons. */
void ki_selection_body(KiSelection *, uint16_t *, unsigned actor, unsigned frame, unsigned variant,
                       int x, int y, int facing, int left, int right);
void ki_selection_widget(KiSelection *, uint16_t *, unsigned pair, unsigned frame, int x, int y);
/* Original274c8 title animation: same authored group, Q12 scale. */
void ki_selection_widget_scale(KiSelection *, uint16_t *, unsigned pair, unsigned frame, int x,
                               int y, unsigned scale);
void ki_selection_text(KiSelection *, uint16_t *, const char *, int x, int y, unsigned font,
                       unsigned shadow);
/* Centered white arcade text with a Q8 downscale and 0–8 coverage fade. */
void ki_selection_text_scaled(KiSelection *, uint16_t *, const char *, int x, int y, unsigned font,
                              int zoom, unsigned fade, int rgba);
/* Source2254c ending text uses a left edge; selection225ac centers names. */
void ki_selection_text_left(KiSelection *, uint16_t *, const char *, int x, int y, unsigned font,
                            unsigned shadow);
void ki_selection_text_left_ink(KiSelection *, uint16_t *, const char *, int x, int y,
                                unsigned font, unsigned shadow, uint16_t ink);
void ki_selection_text_left_rgba(KiSelection *, uint16_t *, const char *, int x, int y,
                                 unsigned font, unsigned shadow);
void ki_selection_text_left_ink_rgba(KiSelection *, uint16_t *, const char *, int x, int y,
                                     unsigned font, unsigned shadow, uint16_t ink);
void ki_selection_text_color_rgba(KiSelection *, uint16_t *, const char *, int x, int y,
                                  unsigned font, uint16_t ink);

/* The arcade menu font has no '>' glyph. */
static inline void ki_selection_submenu_mark(uint16_t *pixels, unsigned x, unsigned y,
                                             uint16_t ink) {
    for (unsigned row = 0; row < 7; ++row) {
        unsigned offset = row < 4 ? row : 6 - row;
        uint16_t *point = pixels + (y + row) * 320 + x + offset;
        point[0] = point[1] = ink;
    }
}

void ki_selection_feedback(KiSelection *, const unsigned variants[2], const unsigned confirmed[2]);
void ki_selection_palette(const KiSelection *, unsigned native_character, unsigned variant,
                          uint16_t colors[128], uint16_t gradient[32]);
unsigned ki_selection_palette_id(const KiSelection *, unsigned native_character, unsigned variant);
void ki_selection_row(KiSelection *, uint16_t *, int offset, int y);
/* Original2a6b8 portrait column, after the caller's scroll update. Native IDs. */
void ki_selection_ladder_column(KiSelection *, uint16_t *, const unsigned opponents[11],
                                unsigned bout, int scroll);
void ki_selection_ladder_side_overlay(KiSelection *, uint16_t *, const unsigned opponents[11],
                                      unsigned bout, int scroll, unsigned human_side);
void ki_selection_ladder_overlay(KiSelection *, uint16_t *, const unsigned opponents[11],
                                 unsigned bout, int scroll);
void ki_selection_ladder_draw(KiSelection *, uint16_t *, const unsigned opponents[11],
                              unsigned bout, int scroll);
/* Original25034 emblem and243f0 names; native cadence/full-bright names until
 * original fade/load ownership is recovered. Movie pixels are drawn first. */
void ki_selection_versus_overlay(KiSelection *, uint16_t *, unsigned movie_tick,
                                 unsigned human_side);
void ki_selection_versus_overlay_rgba(KiSelection *, uint16_t *, unsigned movie_tick,
                                      unsigned human_side);

/* Source247c4/242d8 table40d9a, left/right announcement routing. */
unsigned ki_selection_name_cue(unsigned native_character, unsigned side);

void ki_selection_text_color(KiSelection *, uint16_t *, const char *, int, int, unsigned, uint16_t);
/* Original21ab0 uses glyph IDs directly; grid cells bypass baseline offsets
 * and use font0 for DEL/END. qualification group is source885a0058. */
void ki_selection_grid_glyph(KiSelection *, uint16_t *, unsigned glyph, int x, int y);
void ki_selection_qualify(KiSelection *, uint16_t *, unsigned frame, const uint16_t palette[128],
                          int x, int y);

/* Source2254c/226a4 tabs, explicit ink and source227b8 coverage fade. */
void ki_selection_text_source(KiSelection *, uint16_t *, const char *, int, int, unsigned, uint16_t,
                              unsigned);
void ki_selection_text_source_rgba(KiSelection *, uint16_t *, const char *, int, int, unsigned,
                                   uint16_t, unsigned);
