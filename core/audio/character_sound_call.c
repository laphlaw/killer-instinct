/* The sound call and its mute checks, declared in character_sound_call.h. */

#include "core/audio/character_sound_call.h"
#include <stddef.h>

KiCharacterSoundCallResult ki_character_sound_call_checked(void *v,
                                                           const KiCharacterSoundCallRequest *q) {
    KiCharacterSoundCallContext *c = v;
    KiCharacterSoundCallResult r = {.status = KI_SOUND_CALL_STOPPED,
                                    .stop = KI_SOUND_CALL_BAD_CONTEXT};
    if (!q || q->physical_slot > 1u ||
        (q->kind != KI_SOUND_CALL_SELECTOR && q->kind != KI_SOUND_CALL_DIRECT) ||
        (q->kind == KI_SOUND_CALL_SELECTOR && q->command > 65535u) ||
        (q->kind == KI_SOUND_CALL_DIRECT && q->command > 69535u)) {
        return r;
    }
    uint32_t command = q->command;
    if (q->kind == KI_SOUND_CALL_SELECTOR) {
        r.selector = ki_character_sound_select_checked(
            q->original_character, (uint16_t)command, q->source_a1, c ? c->read32 : NULL,
            c ? c->read16 : NULL, c ? c->read_context : NULL, c ? c->random : NULL,
            c ? c->random_context : NULL);
        if (r.selector.status == KI_CHARACTER_SOUND_STOPPED) {
            r.stop = KI_SOUND_CALL_SELECTOR_STOP;
            r.source_pc = r.selector.source_pc;
            r.read_address = r.selector.read_address;
            r.read_width = r.selector.read_width;
            return r;
        }
        if (r.selector.status == KI_CHARACTER_SOUND_SILENT) {
            r.status = KI_SOUND_CALL_RETURNED_SILENT;
            r.stop = KI_SOUND_CALL_NONE;
            r.source_pc = 0x88003f5cu;
            return r;
        }
        command = r.selector.selected_command;
    }
    r.selected_command = command;
    static const uint32_t pcs[] = {0x88003e18u, 0x88003e28u, 0x88003e38u};
    static const uint32_t addresses[] = {0x8808622bu, 0x8808f5e2u, 0x88086244u};
    for (unsigned gate = command >= 4000u ? 0u : 1u; gate < 3u; ++gate) {
        r.source_pc = pcs[gate];
        r.read_address = addresses[gate];
        r.read_width = 1;
        uint8_t raw;
        if (!c || !c->read_gate8 ||
            !c->read_gate8(c->gate_context, (KiCharacterSoundGate)gate, &raw)) {
            r.stop = KI_SOUND_CALL_GATE;
            return r;
        }
        ++r.completed_gate_reads;
        if (raw) {
            r.status = KI_SOUND_CALL_RETURNED_SUPPRESSED;
            r.stop = KI_SOUND_CALL_NONE;
            r.source_pc = 0x88003f5cu;
            r.read_address = 0;
            r.read_width = 0;
            return r;
        }
    }
    r.stop = KI_SOUND_CALL_CPU_STATUS;
    r.source_pc = 0x88003e44u;
    r.read_address = 0;
    r.read_width = 0;
    return r;
}
