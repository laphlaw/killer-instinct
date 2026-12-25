/* Fill every rank, then exercise combined awards through the game save API. */
#include "platform/n64/src/io/records_store.h"
#include <libdragon.h>
#include <stdio.h>
#include <string.h>

static const KiRecord awards[] = {
    {.character = 0, .hits = 6, .amount = 48501, .initials = "GNU", .centiseconds = 1350},
    {.character = 10, .hits = 12, .amount = 59002, .initials = "KIX", .centiseconds = 975},
    {.character = 0, .hits = 9, .amount = 53003, .initials = "Q17", .centiseconds = 1375},
    {.character = 10,
     .hits = 15,
     .amount = 64004,
     .initials = "WIN",
     .centiseconds = 930,
     .score = 970501},
};

enum { SAVES = 1 + sizeof awards / sizeof awards[0] };

static KiN64RecordsStore store;
static KiRecords expected, loaded;

static void seed(void) {
    expected = (KiRecords){.arcade_clears = 0x255, .dirty = true};
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS; ++i) {
        expected.scores[i] =
            (KiRecord){.score = 950000 - i * 10001, .initials = {'S', 'C', (char)('A' + i)}};
    }
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i) {
        expected.speed[i] = (KiSpeedRecord){.centiseconds = (uint16_t)(1000 + i * 100),
                                            .initials = {'S', 'D', (char)('A' + i)}};
    }
    for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i) {
            expected.combos[c][i] = (KiRecord){.character = c,
                                               .hits = 10 - i,
                                               .amount = 50000 - i * 1000 + c * 101,
                                               .initials = {'C', (char)('A' + c), (char)('A' + i)}};
        }
    }
}

static bool apply_award(unsigned index) {
    const KiRecord *entry = &awards[index];
    const unsigned flags = KI_RECORD_COMBO | KI_RECORD_SPEED | (entry->score ? KI_RECORD_SCORE : 0);
    if (ki_records_submit(&expected, entry) != flags) {
        return false;
    }
    /* The first entry wins the fifth combo slot on amount and takes fifth in Speed. */
    return index || (!memcmp(expected.combos[0][4].initials, entry->initials, 4) &&
                     !memcmp(expected.speed[4].initials, entry->initials, 4));
}

static const char *difference(void) {
    if (expected.arcade_clears != loaded.arcade_clears) {
        return "Arcade clears";
    }
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS; ++i) {
        const KiRecord *a = &expected.scores[i], *b = &loaded.scores[i];
        if (a->score != b->score || memcmp(a->initials, b->initials, 4)) {
            return "score";
        }
    }
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i) {
        const KiSpeedRecord *a = &expected.speed[i], *b = &loaded.speed[i];
        if (a->centiseconds != b->centiseconds || memcmp(a->initials, b->initials, 4)) {
            return "Speed Demon";
        }
    }
    for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i) {
            const KiRecord *a = &expected.combos[c][i], *b = &loaded.combos[c][i];
            if (a->character != b->character || a->hits != b->hits || a->amount != b->amount ||
                memcmp(a->initials, b->initials, 4)) {
                return "combo";
            }
        }
    }
    return NULL;
}

static const char *save_and_check(void) {
    if (!ki_n64_records_save(&store, &expected)) {
        return "start save";
    }
    KiN64RecordsSaveState state;
    do {
        wait_ms(16);
        joypad_poll();
        ki_n64_eeprom_poll();
        state = ki_n64_records_poll(&store, &expected);
    } while (state == KI_N64_RECORDS_SAVING);
    if (state != KI_N64_RECORDS_READY || expected.dirty) {
        return "commit";
    }
    if (ki_n64_records_load(&store, &loaded) != KI_N64_RECORDS_READY) {
        return "reload";
    }
    return difference();
}

static void run(void) {
    seed();
    const char *error = NULL;
    unsigned verified = 0;
    for (unsigned save = 1; save <= SAVES; ++save) {
        console_clear();
        printf("KI SPLIT SAVE CHECK\n\nSaving %u/%u. Keep power on.\n", save, (unsigned)SAVES);
        console_render();
        error = save > 1 && !apply_award(save - 2) ? "award" : save_and_check();
        debugf("SPLIT_STEP save=%u phase=%s\n", save, error ? error : "ok");
        if (error) {
            break;
        }
        ++verified;
    }
    console_clear();
    printf("KI SPLIT SAVE CHECK\n\nSaves verified: %u/%u\n", verified, (unsigned)SAVES);
    if (error) {
        printf("FAIL at save %u: %s\n", verified + 1, error);
        printf("Photograph this screen.\n");
    } else {
        printf("PASS: 75 ranks and clears.\n");
        printf("Power off/on once. No buttons.\n");
    }
    console_render();
    debugf("SPLIT_DONE verified=%u\n", verified);
}

/* Recognize even a partial run, but never overwrite any readable records. */
static unsigned recovered_save(void) {
    seed();
    for (unsigned save = 1; save <= SAVES; ++save) {
        if (save > 1 && !apply_award(save - 2)) {
            return 0;
        }
        if (!difference()) {
            return save;
        }
    }
    return 0;
}

int main(void) {
    debug_init_isviewer();
    console_init();
    console_set_render_mode(RENDER_MANUAL);
    joypad_init();
    console_clear();
    printf("KI SPLIT SAVE CHECK\n\n");
    const KiN64RecordsSaveState state = ki_n64_records_load(&store, &loaded);
    bool can_start = state == KI_N64_RECORDS_EMPTY;
    const unsigned recovered = state == KI_N64_RECORDS_READY ? recovered_save() : 0;
    if (can_start) {
        printf("No saved records found.\n");
        printf("First boot: A runs five saves.\n");
        printf("After reboot: take a photo.\n");
        debugf("SPLIT_READY\n");
    } else if (recovered) {
        printf("Recovered save %u/%u.\n", recovered, (unsigned)SAVES);
        puts(recovered == SAVES ? "PASS: 75 ranks and clears." : "FAIL: earlier save only.");
        debugf("SPLIT_BOOT pass=%u recovered=%u\n", recovered == SAVES, recovered);
    } else {
        printf("Other records or read error.\nNo writes performed.\n");
        debugf("SPLIT_REFUSED state=%u\n", (unsigned)state);
    }
    console_render();
    for (;;) {
        joypad_poll();
        if (can_start && joypad_get_buttons_pressed(JOYPAD_PORT_1).a) {
            can_start = false;
            run();
        }
        wait_ms(16);
    }
}
