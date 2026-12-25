/* Desktop Extras sound test categories over the shared Extras menu. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "platform/desktop/shared/sound_test.h"

static const char *const first_titles[] = {"One", "Two", "Three"};
static const char *const second_titles[] = {"Only"};
static const KiSoundTestSet offered[] = {
    {"First", first_titles, 3},
    {"Second", second_titles, 1},
};

static void arcade_only(void) {
    /* With no pack installed the shared menu behaves as before. */
    KiSoundTestSets sets = {.sets = offered};
    KiFmvMenu menu = {.page = FMV_EXTRAS, .row = 1};
    ki_sound_sets_move(&menu, &sets, FMV_SELECT);
    assert(menu.page == FMV_SOUND_TEST && sets.set == 0 && menu.row == 0);
    const unsigned count = sizeof ki_sound_test_tracks / sizeof *ki_sound_test_tracks;
    assert(ki_sound_sets_tracks(&sets) == count);
    ki_sound_sets_move(&menu, &sets, FMV_LEFT);
    assert(menu.row == count - 1 && !strcmp(ki_sound_sets_title(&sets, menu.row), "Credits"));
    ki_sound_sets_move(&menu, &sets, FMV_BACK);
    assert(menu.page == FMV_EXTRAS && menu.row == 1);
    ki_sound_sets_move(&menu, &sets, FMV_UP);
    ki_sound_sets_move(&menu, &sets, FMV_SELECT);
    assert(menu.page == FMV_CATEGORIES);
}

static void categories(void) {
    KiSoundTestSets sets = {.sets = offered, .count = 2};
    KiFmvMenu menu = {.page = FMV_EXTRAS, .row = 1};
    ki_sound_sets_move(&menu, &sets, FMV_SELECT);
    assert(menu.page == FMV_SOUND_SETS && menu.row == 0 && ki_sound_sets_rows(&menu, &sets) == 3);
    assert(!strcmp(ki_sound_sets_name(&sets, 0), "KI1"));
    assert(!strcmp(ki_sound_sets_name(&sets, 2), "Second"));
    ki_sound_sets_move(&menu, &sets, FMV_LEFT);
    assert(menu.page == FMV_SOUND_SETS && menu.row == 0);
    ki_sound_sets_move(&menu, &sets, FMV_DOWN);
    ki_sound_sets_move(&menu, &sets, FMV_SELECT);
    assert(menu.page == FMV_SOUND_TEST && sets.set == 1 && menu.row == 0);
    assert(ki_sound_sets_tracks(&sets) == 3);
    ki_sound_sets_move(&menu, &sets, FMV_LEFT);
    assert(menu.row == 2 && !strcmp(ki_sound_sets_title(&sets, menu.row), "Three"));
    ki_sound_sets_move(&menu, &sets, FMV_RIGHT);
    assert(menu.row == 0);
    ki_sound_sets_move(&menu, &sets, FMV_BACK);
    assert(menu.page == FMV_SOUND_SETS && menu.row == 1);
    ki_sound_sets_move(&menu, &sets, FMV_UP);
    ki_sound_sets_move(&menu, &sets, FMV_UP);
    assert(menu.row == 2);
    ki_sound_sets_move(&menu, &sets, FMV_SELECT);
    assert(sets.set == 2 && !strcmp(ki_sound_sets_title(&sets, menu.row), "Only"));
    ki_sound_sets_move(&menu, &sets, FMV_RIGHT);
    assert(menu.row == 0);
    ki_sound_sets_move(&menu, &sets, FMV_BACK);
    ki_sound_sets_move(&menu, &sets, FMV_DOWN);
    ki_sound_sets_move(&menu, &sets, FMV_SELECT);
    assert(menu.page == FMV_SOUND_TEST && sets.set == 0);
    assert(!strcmp(ki_sound_sets_title(&sets, menu.row), "Character select"));
    ki_sound_sets_move(&menu, &sets, FMV_BACK);
    ki_sound_sets_move(&menu, &sets, FMV_BACK);
    assert(menu.page == FMV_EXTRAS && menu.row == 1);
    ki_sound_sets_move(&menu, &sets, FMV_SELECT);
    assert(menu.page == FMV_SOUND_SETS && menu.row == 0 && sets.set == 0);
}

int main(void) {
    arcade_only();
    categories();
    puts("PASS sound test categories and the arcade-only menu");
    return 0;
}
