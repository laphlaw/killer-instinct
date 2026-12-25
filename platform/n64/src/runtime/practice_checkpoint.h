#pragma once

#include "core/stages.h"
#include "runtime/practice.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t *data;
    size_t bytes;
    unsigned arena;
    KiPracticeClock clock;
    bool current_arena_only;
} KiN64PracticeCheckpoint;

typedef struct {
    size_t start, end;
} KiN64CheckpointSpan;

/* A saved Practice fight needs its own scene and the shared match state.
 * Combo Challenge rewind checkpoints still copy the whole game. */
static unsigned practice_checkpoint_spans(unsigned arena, bool current_arena_only,
                                          KiN64CheckpointSpan spans[3]) {
    if (!current_arena_only) {
        spans[0] = (KiN64CheckpointSpan){0, sizeof(KiGame)};
        return 1;
    }
#define SPAN(first, next) (KiN64CheckpointSpan){offsetof(KiGame, first), offsetof(KiGame, next)}
    spans[0] = (KiN64CheckpointSpan){0, offsetof(KiGame, layered_scene)};
    unsigned count = 1;
    switch (arena) {
    case KI1_STAGE_CANYON:
        spans[count++] = SPAN(layered_scene, projected_scene);
        break;
    case KI1_STAGE_COLISEUM:
        spans[count++] = SPAN(layered_scene, canyon_scene);
        break;
    case KI1_STAGE_SKY_PLATFORM:
        spans[count++] = SPAN(projected_scene, projected_scene8);
        break;
    case KI1_STAGE_DESERT_ROOFTOP:
        spans[count++] = SPAN(projected_scene8, projected_scene7);
        break;
    case KI1_STAGE_CHICAGO_ROOFTOP:
        spans[count++] = SPAN(projected_scene7, projected_scene6);
        break;
    case KI1_STAGE_CASTLE_ROOFTOP:
        spans[count++] = SPAN(projected_scene6, cpu_ai_state);
        break;
    }
#undef SPAN
    spans[count++] = (KiN64CheckpointSpan){offsetof(KiGame, cpu_ai_state), sizeof(KiGame)};
    return count;
}

static void practice_checkpoint_clear(KiN64PracticeCheckpoint *slot) {
    free(slot->data);
    *slot = (KiN64PracticeCheckpoint){0};
}

/* KiGame owns plain, pointer-free gameplay state. This volatile slot is
 * local to the running ROM. Pack zero runs to conserve the stage's heap. */
static size_t practice_checkpoint_pack(const uint8_t *raw, size_t bytes, uint8_t *out) {
    size_t written = 0;
    for (size_t at = 0; at < bytes;) {
        const bool literal = raw[at] != 0;
        size_t run = 1;
        while (run < 128 && at + run < bytes && (raw[at + run] != 0) == literal) {
            ++run;
        }
        if (out) {
            out[written] = (literal ? 128 : 0) | (run - 1);
            if (literal) {
                memcpy(out + written + 1, raw + at, run);
            }
        }
        written += 1 + (literal ? run : 0);
        at += run;
    }
    return written;
}

static bool practice_checkpoint_save_mode(KiN64PracticeCheckpoint *slot, const KiGame *game,
                                          KiPracticeClock clock, bool current_arena_only) {
    const uint8_t *raw = (const uint8_t *)game;
    KiN64CheckpointSpan spans[3];
    const unsigned count =
        practice_checkpoint_spans(game->simulation.stage, current_arena_only, spans);
    size_t bytes = 0;
    for (unsigned i = 0; i < count; ++i) {
        bytes +=
            practice_checkpoint_pack(raw + spans[i].start, spans[i].end - spans[i].start, NULL);
    }
    uint8_t *data = malloc(bytes);
    if (!data) {
        return false;
    }
    size_t at = 0;
    for (unsigned i = 0; i < count; ++i) {
        at += practice_checkpoint_pack(raw + spans[i].start, spans[i].end - spans[i].start,
                                       data + at);
    }
    practice_checkpoint_clear(slot);
    *slot =
        (KiN64PracticeCheckpoint){data, bytes, game->simulation.stage, clock, current_arena_only};
    return true;
}

static bool practice_checkpoint_save(KiN64PracticeCheckpoint *slot, const KiGame *game,
                                     KiPracticeClock clock) {
    return practice_checkpoint_save_mode(slot, game, clock, false);
}

static bool practice_checkpoint_unpack(const KiN64PracticeCheckpoint *slot, uint8_t *raw) {
    KiN64CheckpointSpan spans[3];
    const unsigned count = practice_checkpoint_spans(slot->arena, slot->current_arena_only, spans);
    size_t at = 0;
    for (unsigned i = 0; i < count; ++i) {
        for (size_t written = spans[i].start; written < spans[i].end;) {
            if (at == slot->bytes) {
                return false;
            }
            const unsigned token = slot->data[at++];
            const unsigned run = (token & 127) + 1;
            const unsigned literal = token & 128 ? run : 0;
            if (run > spans[i].end - written || literal > slot->bytes - at) {
                return false;
            }
            if (raw && literal) {
                memcpy(raw + written, slot->data + at, literal);
            } else if (raw) {
                memset(raw + written, 0, run);
            }
            at += literal;
            written += run;
        }
    }
    return at == slot->bytes;
}

static bool practice_checkpoint_restore(const KiN64PracticeCheckpoint *slot, KiGame *game) {
    if (!slot->data || slot->arena != game->simulation.stage ||
        !practice_checkpoint_unpack(slot, NULL)) {
        return false;
    }
    return practice_checkpoint_unpack(slot, (uint8_t *)game);
}
