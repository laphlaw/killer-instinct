#include "core/effects/effects.h"
#include <stdint.h>

#include "assets/shadow_trail_profile.h"

/* Each index entry pairs a 20-bit pose key with a 12-bit byte offset.
 * The final entry is just the end offset, excluded from the search. */
static unsigned trail_mask(const unsigned *poses, unsigned count) {
    unsigned lo = 0, hi = sizeof shadow_index / sizeof *shadow_index - 1;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        unsigned key = shadow_index[mid] >> 12;
        if (key < poses[0]) {
            lo = mid + 1;
        } else if (key > poses[0]) {
            hi = mid;
        } else {
            unsigned end = shadow_index[mid + 1] & 4095;
            for (unsigned at = shadow_index[mid] & 4095; at < end;) {
                unsigned keep = shadow_records[at++];
                /* The front pose is always retained, so its bit encodes length. */
                unsigned length = 32 - __builtin_clz(keep);
                if (length == count) {
                    unsigned j = 1;
                    while (j < count &&
                           shadow_index[shadow_records[at + j - 1]] >> 12 == poses[j]) {
                        ++j;
                    }
                    if (j == count) {
                        return keep;
                    }
                }
                at += length - 1;
            }
            break;
        }
    }
    return 0;
}

bool ki_n64_ultra_active(const KiEffectsState *);

/* The tail is furthest behind the moving fighter. Keep a second pose where
 * the two-pose trail sustained 50 FPS on Mountain Temple. Spinal already
 * has an Ultra in the calibrated profile. */
static unsigned ultra_mask(unsigned character, unsigned count) {
    switch (character) {
    case KI_CHARACTER_COMBO:
    case KI_CHARACTER_JAGO:
    case KI_CHARACTER_CINDER:
        return (1u << (count - 1)) | 1u;
    case KI_CHARACTER_FULGORE:
    case KI_CHARACTER_SABREWULF:
    case KI_CHARACTER_ORCHID:
    case KI_CHARACTER_THUNDER:
    case KI_CHARACTER_GLACIUS:
    case KI_CHARACTER_RIPTOR:
        return 1u;
    default:
        return 0;
    }
}

unsigned ki_n64_omitted_shadows(const KiEffectsState *state) {
    if (state->active < 2) {
        return 0;
    }
    unsigned poses[6], slots[6], count = 0, owner = 0;
    for (unsigned j = 0; j < 32; ++j) {
        unsigned slot = state->order[j];
        const KiEffect *e = &state->actors[slot];
        if (slot < 2 || e->type != 31 || !e->frame || (e->render_flags & 1)) {
            continue;
        }
        if (count == 6 || (count && e->owner != owner) || (unsigned)e->character >= 16 ||
            e->group >= 256 || e->frame >= 256) {
            return 0;
        }
        poses[count] = (e->group << 12) | (e->frame << 4) | e->character;
        slots[count++] = slot;
        owner = e->owner;
    }
    if (count < 2) {
        return 0;
    }
    unsigned keep = 0;
    if (ki_n64_ultra_active(state)) {
        unsigned character = state->actors[slots[0]].character;
        for (unsigned j = 1; j < count; ++j) {
            if (state->actors[slots[j]].character != character) {
                return 0;
            }
        }
        keep = ultra_mask(character, count);
    }
    if (!keep) {
        keep = trail_mask(poses, count);
    }
    if (!keep) {
        return 0;
    }
    unsigned omitted = 0;
    /* Poses are front to back. Bit zero represents the oldest ghost. */
    for (unsigned j = 0; j < count; ++j) {
        if (!(keep & (1u << (count - 1 - j)))) {
            omitted |= 1u << slots[j];
        }
    }
    return omitted;
}
