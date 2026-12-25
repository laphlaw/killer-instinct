#include "core/audio/character_sound_data.h"
#include <assert.h>
#include <stdio.h>
extern KiCharacterSoundDataView *sound_cpp_view(void);
extern unsigned sound_cpp_stage(void);

int main(void) {
    KiCharacterSoundDataView *v = sound_cpp_view();
    assert(ki_character_sound_data_valid(v));
    assert(sound_cpp_stage() == 1);
    unsigned roots = 0, cells = 0;
    for (size_t t = 0; t < v->source_count; ++t) {
        const KiAudioSourceTable *s = &v->sources[t];
        uint32_t w = 0;
        assert(ki_character_sound_data_read32(v, 0x88033d70u + s->original_id * 4u, &w) &&
               w == s->start);
        ++roots;
        for (uint32_t a = s->start; a <= s->terminator; a += 2) {
            uint16_t h = 0xeeee;
            assert(ki_character_sound_data_read16(v, a, &h));
            ++cells;
        }
    }
    assert(roots == 11 && cells == 1912);
    puts("C/C++ one-bank link: 11 roots +1912 cells PASS");
    return 0;
}
