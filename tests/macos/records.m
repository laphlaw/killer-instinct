#include "platform/desktop/shared/records_store.h"
#include "runtime/session.h"
#include "runtime/attract.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static KiGame game;
static KiSession session;
static KiRecords records;

static void step(unsigned held, unsigned pressed, bool confirm, bool back) {
    unsigned h[2] = {held, 0}, p[2] = {pressed, 0}, out[2] = {99, 99};
    assert(!ki_session_step(&session, &game, h, p, confirm, back, out));
    assert(!out[0] && !out[1]);
}

int main(int argc, const char **argv) {
    @autoreleasepool {
        assert(argc == 2);
        NSString *path = @(argv[1]);
        KiRecord entry = {
            .score = 10000, .hits = 12, .amount = 15000, .character = 4, .initials = "ABC"};
        assert(ki_records_qualifies(&records, &entry) == 3);
        assert(ki_records_submit(&records, &entry) == 3);
        for (unsigned i = 0; i < 12; ++i) {
            entry.score += 1000;
            entry.hits = i + 3;
            entry.amount = 99999 - i;
            assert(ki_records_submit(&records, &entry) & KI_RECORD_SCORE);
        }
        assert(records.scores[0].score == 22000 && records.scores[9].score == 13000);
        assert(records.combos[4][0].hits == 14 && records.combos[4][4].hits == 11);
        /* Hits outrank amount, then amount breaks equal-hit ties. */
        entry.hits = 14;
        entry.amount = 100000;
        ki_records_submit(&records, &entry);
        assert(records.combos[4][0].amount == 100000);
        entry.character = 9;
        entry.hits = 2;
        entry.score = 0;
        assert(!ki_records_qualifies(&records, &entry));
        entry.character = 11;
        entry.hits = 255;
        assert(!ki_records_submit(&records, &entry));
        NSString *originalDirectory = NSFileManager.defaultManager.currentDirectoryPath;
        assert([NSFileManager.defaultManager
                  createDirectoryAtPath:path.stringByDeletingLastPathComponent
            withIntermediateDirectories:YES
                             attributes:nil
                                  error:NULL]);
        assert([NSFileManager.defaultManager
            changeCurrentDirectoryPath:path.stringByDeletingLastPathComponent]);
        assert(ki_records_save(&records, path.lastPathComponent));
        assert([NSFileManager.defaultManager changeCurrentDirectoryPath:originalDirectory]);
        assert(ki_records_save(&records, path));
        KiRecords restored = {0};
        assert(ki_records_load(&restored, path));
        records.dirty = false;
        assert(!memcmp(&restored, &records, sizeof(records)));
        NSData *valid = [NSData dataWithContentsOfFile:path];
        /* Legacy sparse saves replace initialized defaults with zero slots.
         * Cabinet startup backfills only those slots, never earned records. */
        KiRecords cabinet;
        ki_records_init(&cabinet);
        for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
            for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i) {
                assert(cabinet.combos[c][i].hits == 3 && cabinet.combos[c][i].character == c &&
                       !strcmp(cabinet.combos[c][i].initials, "AAA"));
            }
        }
        assert(ki_records_load(&cabinet, path));
        assert(!cabinet.combos[0][0].hits);
        KiRecords expected = cabinet;
        for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
            for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i) {
                if (!expected.combos[c][i].hits) {
                    expected.combos[c][i] =
                        (KiRecord){.hits = 3, .character = c, .initials = "AAA"};
                }
            }
        }
        ki_records_fill_combo_defaults(&cabinet);
        assert(!memcmp(&cabinet, &expected, sizeof(cabinet)) && !cabinet.dirty);
        ki_records_fill_combo_defaults(&cabinet);
        assert(!memcmp(&cabinet, &expected, sizeof(cabinet)));
        cabinet.dirty = true;
        ki_records_fill_combo_defaults(&cabinet);
        assert(cabinet.dirty);
        cabinet.dirty = false;
        assert([valid isEqualToData:[NSData dataWithContentsOfFile:path]]);
        assert(ki_records_save(&cabinet, path));
        cabinet = (KiRecords){0};
        assert(ki_records_load(&cabinet, path));
        assert(!memcmp(&cabinet, &expected, sizeof(cabinet)));
        assert([valid writeToFile:path atomically:YES]);
        assert(!ki_records_save(&records, path.stringByDeletingLastPathComponent));
        assert([valid isEqualToData:[NSData dataWithContentsOfFile:path]]);
        for (NSString *invalid in @[
                 @"{}", @"{\"format\":\"KIRecords\",\"version\":2}",
                 @"{\"format\":\"KIRecords\",\"version\":true}"
             ]) {
            assert([invalid writeToFile:path
                             atomically:YES
                               encoding:NSUTF8StringEncoding
                                  error:NULL]);
            assert(!ki_records_load(&restored, path));
            assert(!memcmp(&restored, &records, sizeof(records)));
        }
        assert([valid writeToFile:path atomically:YES]);

        memset(&records, 0, sizeof(records));
        entry = (KiRecord){.score = UINT32_C(0x80000000),
                           .hits = 3,
                           .amount = UINT32_C(0x80000000),
                           .character = 1,
                           .initials = "NEG"};
        assert(ki_records_submit(&records, &entry) == 3);
        entry.score = 100;
        entry.amount = 100;
        memcpy(entry.initials, "POS", 4);
        assert(ki_records_submit(&records, &entry) == 3);
        assert(records.scores[0].score == 100 && records.scores[1].score == UINT32_C(0x80000000));
        assert(records.combos[1][0].amount == 100 &&
               records.combos[1][1].amount == UINT32_C(0x80000000));
        assert(ki_records_save(&records, path));
        restored = (KiRecords){0};
        assert(ki_records_load(&restored, path));
        records.dirty = false;
        assert(!memcmp(&restored, &records, sizeof(records)));
        records.arcade_clears = (1u << KI_CHARACTER_FULGORE) | (1u << KI_CHARACTER_JAGO);
        assert(ki_records_save(&records, path));
        restored = (KiRecords){0};
        assert(ki_records_load(&restored, path));
        assert(restored.arcade_clears == records.arcade_clears);
        assert(restored.scores[0].score == records.scores[0].score);
        memset(&records, 0, sizeof(records));
        ki_session_init(&session, 4, 2);
        session.records = &records;
        session.phase = KI_SESSION_RESULT;
        session.winner = 0;
        game.combat.finishing.result_owner = 1;
        game.combat.finishing.result_ticks = 60;
        game.combat.vitals[1].defeated = 1;
        const unsigned bout_score = 1010600;
        game.combat.vitals[0].score = bout_score;
        game.combat.commands[0].best_combo = 17;
        game.combat.announcer.best_combo_amount[0] = 26000;
        game.combat.finishing.display = 1;
        step(16, 16, true, false);
        assert(session.phase == KI_SESSION_VICTORY_MOVIE && session.bout == 0 && !records.dirty);
        step(0, 0, true, false); /* Host skip preserves post-movie entry gate. */
        assert(session.phase == KI_SESSION_INITIALS && session.initial_grid_x == 6 &&
               session.initial_grid_y == 3);
        assert(!strcmp(session.pending_record.initials, "   ") &&
               session.pending_record.score == bout_score);
        step(16, 16, false, false);
        assert(!session.initials_armed);
        step(0, 0, false, false);
        assert(session.initials_armed);
        /* Original attack shortcuts: C=36,A=9,B=18; commit only on fullrelease. */
        const unsigned chords[] = {36, 9, 18};
        for (unsigned i = 0; i < 3; ++i) {
            step(chords[i] << 4, chords[i] << 4, false, false);
            assert(session.initial_cursor == i && !records.dirty);
            step(0, 0, false, false);
        }
        assert(!strcmp(session.pending_record.initials, "CAB") && session.initial_completion == 30);
        for (unsigned i = 0; i < 28; ++i) {
            step(0, 0, false, false);
        }
        assert(session.phase == KI_SESSION_INITIALS && !records.dirty);
        step(0, 0, false, false);
        assert(session.phase == KI_SESSION_LADDER && session.bout == 1 && records.dirty);
        assert(!strcmp(records.scores[0].initials, "CAB") && records.scores[0].score == bout_score);
        assert(records.combos[4][0].hits == 17 && records.combos[4][0].amount == 26000);
        assert(session.score[0] == 0 && game.combat.vitals[0].score == bout_score);
        assert(ki_records_save(&records, path) && ki_records_load(&restored, path));
        assert(restored.scores[0].score == bout_score);
        step(0, 0, false, false);
        assert(!records.scores[1].score);

        session.phase = KI_SESSION_RESULT;
        session.winner = 0;
        session.records_checked = false;
        game.combat.finishing.display = 0;
        step(0, 0, false, false);
        step(0, 0, false, false);
        assert(session.phase == KI_SESSION_INITIALS);
        /* Row/column wrap, held directions do not repeat; END accepts blank. */
        step(2 | 8, 2 | 8, false, false);
        assert(session.initial_grid_x == 0 && session.initial_grid_y == 0 &&
               session.pending_record.initials[0] == 'A');
        step(2 | 8, 0, false, false);
        assert(session.initial_grid_x == 0 && session.initial_grid_y == 0);
        step(0, 0, false, false);
        step(1 | 4, 1 | 4, false, false);
        assert(session.initial_grid_x == 6 && session.initial_grid_y == 3);
        step(16, 16, false, false);
        step(0, 0, false, false);
        assert(session.initial_completion == 30);
        for (unsigned i = 0; i < 29; ++i) {
            step(0, 0, false, false);
        }
        assert(session.phase == KI_SESSION_LADDER && !strcmp(records.scores[0].initials, "   "));
        /* Timeout retains current preview and pads following slots. */
        session.phase = KI_SESSION_RESULT;
        session.records_checked = false;
        step(0, 0, false, false);
        step(0, 0, false, false);
        step(2 | 8, 2 | 8, false, false);
        session.initial_remaining = 1;
        step(0, 0, false, false);
        assert(session.initial_completion == 30);
        for (unsigned i = 0; i < 29; ++i) {
            step(0, 0, false, false);
        }
        assert(session.phase == KI_SESSION_LADDER && !strcmp(records.scores[0].initials, "A  "));

        ki_session_start_attract(&session);
        session.phase_ticks = ki_attract_media_ticks(session.attract_cycle) - 1;
        step(0, 0, false, false);
        assert(session.phase == KI_SESSION_ATTRACT_RECORDS);
        step(16, 16, false, false);
        assert(session.phase == KI_SESSION_SELECT);
        step(16, 0, false, false);
        assert(!session.confirmed[0]); /* Wake is consumed through release. */
        printf("RECORDS_RESULT source_order bounded_rows atomic_reload malformed_no_mutation "
               "post_bout settled_awards arcade_grid chords release blank_end timeout "
               "victory_before_entry handoff_once attract_wake passed\n");
    }
}
