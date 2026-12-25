#pragma once

/* Desktop Extras sound test categories: the arcade music and, for each music
 * pack the host has installed, that pack's recordings. Wraps the shared Extras
 * menu; with no category beyond the arcade music it changes nothing. */

#include <stdbool.h>
#include "runtime/fmv_viewer.h"

/* The category list. The shared menu stops at FMV_SOUND_TEST. */
enum { FMV_SOUND_SETS = FMV_SOUND_TEST + 1 };

typedef struct {
    const char *name;
    const char *const *titles;
    unsigned count;
} KiSoundTestSet;

/* sets lists the categories offered besides the arcade music. set is 0 for
 * the arcade music and i + 1 for sets[i]. */
typedef struct {
    const KiSoundTestSet *sets;
    unsigned count, set;
} KiSoundTestSets;

static inline unsigned ki_sound_sets_tracks(const KiSoundTestSets *s) {
    return s->set ? s->sets[s->set - 1].count
                  : sizeof ki_sound_test_tracks / sizeof *ki_sound_test_tracks;
}

static inline const char *ki_sound_sets_name(const KiSoundTestSets *s, unsigned set) {
    return set ? s->sets[set - 1].name : "KI1";
}

static inline const char *ki_sound_sets_title(const KiSoundTestSets *s, unsigned row) {
    return s->set ? s->sets[s->set - 1].titles[row] : ki_sound_test_tracks[row].title;
}

/* Rows of the page the menu is on, for pointer hit tests. */
static inline unsigned ki_sound_sets_rows(const KiFmvMenu *menu, const KiSoundTestSets *s) {
    return menu->page == FMV_SOUND_SETS ? s->count + 1 : ki_fmv_menu_rows(menu);
}

/* Moves through the categories; any other move goes to the shared menu. */
static inline void ki_sound_sets_move(KiFmvMenu *menu, KiSoundTestSets *s, unsigned command) {
    if (!s->count) {
        s->set = 0;
        ki_fmv_menu_move(menu, command);
        return;
    }
    if (menu->page == FMV_EXTRAS && menu->row == 1 && command == FMV_SELECT) {
        menu->page = FMV_SOUND_SETS;
        menu->row = 0;
        s->set = 0;
    } else if (menu->page == FMV_SOUND_SETS) {
        const unsigned count = s->count + 1;
        if (command == FMV_UP || command == FMV_DOWN) {
            menu->row = (menu->row + (command == FMV_UP ? count - 1 : 1)) % count;
        } else if (command == FMV_SELECT) {
            s->set = menu->row;
            menu->page = FMV_SOUND_TEST;
            menu->row = 0;
        } else if (command == FMV_BACK) {
            menu->page = FMV_EXTRAS;
            menu->row = 1;
        }
    } else if (menu->page == FMV_SOUND_TEST) {
        const unsigned count = ki_sound_sets_tracks(s);
        if (command == FMV_LEFT || command == FMV_UP) {
            menu->row = (menu->row + count - 1) % count;
        } else if (command == FMV_RIGHT || command == FMV_DOWN) {
            menu->row = (menu->row + 1) % count;
        } else if (command == FMV_BACK) {
            menu->page = FMV_SOUND_SETS;
            menu->row = s->set;
        }
    } else {
        ki_fmv_menu_move(menu, command);
    }
}

/* Draws the category list, or a category's sound test, in the arcade font. */
static inline bool ki_sound_sets_draw(const KiFmvMenu *menu, const KiSoundTestSets *s,
                                      KiSelection *selection, uint16_t *pixels) {
    if (!s->count || (menu->page != FMV_SOUND_SETS && menu->page != FMV_SOUND_TEST)) {
        return false;
    }
    ki_selection_art_background(&selection->art, pixels);
    ki_fmv_arcade_menu_text(selection, pixels, "Sound test", 32, 1, false, false);
    if (menu->page == FMV_SOUND_SETS) {
        for (unsigned i = 0; i <= s->count; ++i) {
            ki_fmv_arcade_menu_text(selection, pixels, ki_sound_sets_name(s, i), 102 + i * 19, 2,
                                    i == menu->row, false);
        }
        ki_selection_text(selection, pixels, "SELECT   BACK", 160, 201, 2, 0);
        return true;
    }
    ki_fmv_arcade_menu_text(selection, pixels, ki_sound_sets_name(s, s->set), 68, 2, false, false);
    ki_fmv_arcade_menu_text(selection, pixels, ki_sound_sets_title(s, menu->row), 110, 2, false,
                            false);
    ki_fmv_draw_arrows(pixels, 110, 0x7fff);
    ki_selection_text(selection, pixels, menu->sound_playing ? "STOP   BACK" : "PLAY   BACK", 160,
                      201, 2, 0);
    return true;
}
