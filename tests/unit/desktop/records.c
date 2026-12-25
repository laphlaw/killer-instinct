/* Run the same cabinet persistence contract against each desktop file adapter. */
#include "platform/desktop/shared/records_store.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void write_fixture(const char *path, const char *data) {
    FILE *file = fopen(path, "wb");
    assert(file && fputs(data, file) >= 0 && fclose(file) == 0);
}

static void verify_records(KiAppPath path) {
    KiRecords records = {0}, loaded = {0};
    KiRecord entry = {
        .score = 120000, .amount = 22000, .hits = 8, .character = 1, .initials = "KI "};
    assert(ki_records_submit(&records, &entry) == (KI_RECORD_SCORE | KI_RECORD_COMBO));
    assert(ki_records_save(&records, path) && ki_records_load(&loaded, path));
    assert(loaded.scores[0].score == 120000 && loaded.combos[1][0].hits == 8);
    assert(!loaded.arcade_clears);

    ki_records_fill_combo_defaults(&records);
    assert(records.combos[1][0].hits == 8 && records.combos[1][1].hits == 3);
    entry.score += 1000;
    ++entry.hits;
    assert(ki_records_submit(&records, &entry) == (KI_RECORD_SCORE | KI_RECORD_COMBO));
    records.arcade_clears = 1u << 1;
    assert(ki_records_save(&records, path) && ki_records_load(&loaded, path));
    assert(loaded.arcade_clears == (1u << 1) && !loaded.dirty);
    assert(loaded.scores[0].score == 121000 && loaded.scores[1].score == 120000);
    assert(loaded.combos[1][0].hits == 9 && loaded.combos[1][1].hits == 8);
    assert(!loaded.speed[0].centiseconds);

    KiRecord win = {.centiseconds = 1250, .initials = "FST"};
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i) {
        assert(ki_records_submit(&records, &win) == KI_RECORD_SPEED);
        win.centiseconds -= 50;
    }
    win.centiseconds = 1300;
    assert(!ki_records_submit(&records, &win));
    assert(ki_records_save(&records, path) && ki_records_load(&loaded, path));
    assert(loaded.speed[0].centiseconds == 800 && !strcmp(loaded.speed[0].initials, "FST"));
    assert(loaded.speed[KI_RECORD_SPEED_ROWS - 1].centiseconds == 1250);
    assert(loaded.arcade_clears == (1u << 1) && loaded.scores[0].score == 121000);

    const char *bad[] = {
        "{",
        "{\"format\":\"KIRecords\",\"version\":1,\"scores\":["
        "{\"initials\":\"ABC\",\"score\":4294967296,\"amount\":0,\"hits\":8,\"character\":1}],"
        "\"combos\":[[],[],[],[],[],[],[],[],[],[],[]]}",
        "{\"format\":\"KIRecords\",\"version\":3,\"arcadeClears\":0,\"scores\":[],"
        "\"combos\":[[],[],[],[],[],[],[],[],[],[],[]],"
        "\"speed\":[{\"initials\":\"ABC\",\"centiseconds\":1200},"
        "{\"initials\":\"DEF\",\"centiseconds\":1100}]}",
    };
    KiRecords before;
    memcpy(&before, &loaded, sizeof before);
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        write_fixture(KI_CPATH(path), bad[i]);
        assert(!ki_records_load(&loaded, path));
        assert(memcmp(&before, &loaded, sizeof loaded) == 0);
    }
    assert(remove(KI_CPATH(path)) == 0 && ki_records_load(&loaded, path));
    assert(memcmp(&before, &loaded, sizeof loaded) == 0);
    puts("PASS cabinet records ranking, legacy backfill, native persistence and corrupt-save "
         "rejection");
}

int main(int argc, const char **argv) {
    assert(argc == 2);
#ifdef KI_SDL_HOST
    verify_records(argv[1]);
#else
    @autoreleasepool {
        verify_records(@(argv[1]));
    }
#endif
}
