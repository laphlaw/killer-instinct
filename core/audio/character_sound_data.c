/* Validation of, and arcade-address reads from, the compact character
 * sound tables declared in character_sound_data.h. */

#include "core/audio/character_sound_data.h"
#include <limits.h>

bool ki_character_sound_data_valid(const KiCharacterSoundDataView *v) {
    if (!v || !v->entries || !v->commands || !v->ranges || !v->sources || v->source_count != 11u ||
        v->range_count != 11u || !v->entry_count || v->entry_count > UINT16_MAX ||
        !v->command_count || v->command_count > UINT16_MAX) {
        return false;
    }
    unsigned ids = 0;
    size_t next_entry = 0, next_command = 0;
    for (size_t t = 0; t < v->source_count; ++t) {
        const KiAudioSourceTable *s = &v->sources[t];
        const KiAudioRange *range = &v->ranges[t];
        if (s->original_id < 1u || s->original_id > 11u || (ids & (1u << s->original_id)) ||
            s->terminator_value != 0u || (s->start & 1u) || (s->terminator & 1u) ||
            s->start >= s->terminator || !range->count || range->start != next_entry ||
            range->count > v->entry_count - next_entry) {
            return false;
        }
        ids |= 1u << s->original_id;
        uint64_t end = (uint64_t)s->terminator + 2u;
        if ((uint64_t)s->start < 0x88033da0u && end > 0x88033d74u) {
            return false;
        }
        for (size_t j = 0; j < t; ++j) {
            uint64_t other_end = (uint64_t)v->sources[j].terminator + 2u;
            if ((uint64_t)s->start < other_end && (uint64_t)v->sources[j].start < end) {
                return false;
            }
        }
        uint64_t cursor = s->start;
        for (size_t i = 0; i < range->count; ++i) {
            const KiAudioEntry *e = &v->entries[next_entry++];
            if (!e->selector || e->selector > 0x7fffu || !e->count || e->count > 0x7fffu ||
                e->offset != next_command || e->count > v->command_count - next_command) {
                return false;
            }
            next_command += e->count;
            cursor += 4u + (uint64_t)e->count * 2u;
            if (cursor > s->terminator) {
                return false;
            }
        }
        if (cursor != s->terminator) {
            return false;
        }
    }
    return next_entry == v->entry_count && next_command == v->command_count;
}

bool ki_character_sound_data_read32(void *context, uint32_t address, uint32_t *out) {
    const KiCharacterSoundDataView *v = context;
    if (!out || (address & 3u) || !ki_character_sound_data_valid(v)) {
        return false;
    }
    for (size_t t = 0; t < v->source_count; ++t) {
        const KiAudioSourceTable *s = &v->sources[t];
        if (address == 0x88033d70u + (uint32_t)s->original_id * 4u) {
            *out = s->start;
            return true;
        }
    }
    return false;
}

bool ki_character_sound_data_read16(void *context, uint32_t address, uint16_t *out) {
    const KiCharacterSoundDataView *v = context;
    if (!out || (address & 1u) || !ki_character_sound_data_valid(v)) {
        return false;
    }
    for (size_t t = 0; t < v->source_count; ++t) {
        const KiAudioSourceTable *s = &v->sources[t];
        const KiAudioRange *range = &v->ranges[t];
        if (address == s->terminator) {
            *out = s->terminator_value;
            return true;
        }
        if (address < s->start || address >= s->terminator) {
            continue;
        }
        uint32_t cursor = s->start;
        for (size_t i = 0; i < range->count; ++i) {
            const KiAudioEntry *e = &v->entries[range->start + i];
            uint32_t next = cursor + 4u + (uint32_t)e->count * 2u;
            uint16_t value;
            if (address == cursor) {
                value = e->selector;
            } else if (address == cursor + 2u) {
                value = e->count;
            } else if (address >= cursor + 4u && address < next) {
                size_t choice = (address - cursor - 4u) / 2u;
                value = v->commands[e->offset + choice];
            } else {
                cursor = next;
                continue;
            }
            *out = value;
            return true;
        }
    }
    return false;
}
