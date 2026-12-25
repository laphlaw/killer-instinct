/* The character sound selector declared in character_sound.h. */

#include "core/audio/character_sound.h"
#include <stddef.h>

static int32_t signed_half(uint16_t v) {
    return v & 0x8000u ? (int32_t)v - 0x10000 : (int32_t)v;
}

KiCharacterSoundResult
ki_character_sound_select_checked(uint8_t original_character, uint16_t command, uint32_t side,
                                  KiCharacterSoundRead32 read32, KiCharacterSoundRead16 read16,
                                  void *read_context, KiCpuAiRandomChecked random,
                                  void *random_context) {
    KiCharacterSoundResult r = {0};
    if (command == 0u) {
        r.status = KI_CHARACTER_SOUND_SILENT;
        r.source_pc = 0x88003f5cu;
        return r;
    }
    r.status = KI_CHARACTER_SOUND_STOPPED;
    r.source_pc = 0x88003d94u;
    r.read_address = 0x88033d70u + (uint32_t)original_character * 4u;
    r.read_width = 4;
    uint32_t row;
    if (!read32 || !read32(read_context, r.read_address, &row)) {
        r.stop = KI_CHARACTER_SOUND_DATA;
        return r;
    }
    ++r.completed_reads;
    r.row_cursor = row;
    for (;;) {
        uint16_t raw;
        r.source_pc = 0x88003d98u;
        r.read_address = row;
        r.read_width = 2;
        if (row & 1u) {
            r.stop = KI_CHARACTER_SOUND_ALIGNMENT;
            return r;
        }
        if (!read16 || !read16(read_context, row, &raw)) {
            r.stop = KI_CHARACTER_SOUND_DATA;
            return r;
        }
        ++r.completed_reads;
        uint32_t selector = (uint32_t)signed_half(raw);
        if (command == selector) {
            break;
        }
        if (selector == 0u) {
            r.status = KI_CHARACTER_SOUND_SILENT;
            r.source_pc = 0x88003f5cu;
            return r;
        }
        r.source_pc = 0x88003dacu;
        r.read_address = row + 2u;
        if (!read16 || !read16(read_context, r.read_address, &raw)) {
            r.stop = KI_CHARACTER_SOUND_DATA;
            return r;
        }
        ++r.completed_reads;
        r.count = signed_half(raw);
        if (r.count <= 0) {
            r.source_pc = 0x88003db0u;
            r.read_address = 0;
            r.read_width = 0;
            r.stop = KI_CHARACTER_SOUND_COUNT_DOMAIN;
            return r;
        }
        row += ((uint32_t)r.count << 1) + 4u;
        r.row_cursor = row;
    }
    r.source_pc = 0x88003ddcu;
    r.read_address = 0;
    r.read_width = 0;
    uint32_t draw;
    if (!ki_cpu_ai_random_request(NULL, random, random_context, &draw)) {
        r.stop = KI_CHARACTER_SOUND_RANDOM;
        return r;
    }
    r.successful_draws = 1;
    uint16_t raw;
    r.source_pc = 0x88003de8u;
    r.read_address = row + 2u;
    r.read_width = 2;
    if (!read16 || !read16(read_context, r.read_address, &raw)) {
        r.stop = KI_CHARACTER_SOUND_DATA;
        return r;
    }
    ++r.completed_reads;
    r.count = signed_half(raw);
    if (r.count <= 0) {
        r.source_pc = 0x88003decu;
        r.read_address = 0;
        r.read_width = 0;
        r.stop = KI_CHARACTER_SOUND_COUNT_DOMAIN;
        return r;
    }
    r.row_cursor = row + ((draw % (uint32_t)r.count) << 1);
    r.source_pc = 0x88003e00u;
    r.read_address = r.row_cursor + 4u;
    if (!read16 || !read16(read_context, r.read_address, &raw)) {
        r.stop = KI_CHARACTER_SOUND_DATA;
        return r;
    }
    ++r.completed_reads;
    r.selected_command = (uint32_t)raw + (side ? 2000u : 0u);
    r.status = KI_CHARACTER_SOUND_SELECTED;
    r.source_pc = 0x88003e08u;
    return r;
}
