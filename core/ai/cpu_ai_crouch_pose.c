/* The crouch-pose routine declared in cpu_ai_crouch_pose.h. */

#include "core/ai/cpu_ai_crouch_pose.h"

static int32_t signed_half(uint16_t v) {
    return v < 0x8000u ? (int32_t)v : (int32_t)v - 0x10000;
}

static int32_t signed_byte(uint8_t v) {
    return v < 0x80u ? (int32_t)v : (int32_t)v - 0x100;
}

static int32_t signed_word(uint32_t v) {
    return v < UINT32_C(0x80000000) ? (int32_t)v : -1 - (int32_t)~v;
}

static bool byte(KiCpuAiCrouchPoseResult *r, uint32_t pc, uint32_t a, KiCpuAiHintReadByte read,
                 void *context, uint8_t *v) {
    uint8_t scratch;
    if (read && read(context, a, &scratch)) {
        *v = scratch;
        return true;
    }
    r->status = KI_CPU_AI_CROUCH_STOPPED;
    r->source_address = pc;
    r->read_address = a;
    return false;
}

KiCpuAiCrouchPoseResult ki_cpu_ai_crouch_pose_checked(KiCpuAiCrouchPoseOwners *o, uint8_t character,
                                                      uint32_t working, uint32_t local,
                                                      uint32_t stored, KiCpuAiHintReadByte read,
                                                      void *context) {
    KiCpuAiCrouchPoseResult r = {KI_CPU_AI_CROUCH_BAD_CONTEXT, 0x88006830u, 0, local, stored};
    if (!o) {
        return r;
    }
    uint32_t pointer = 0, root = 0x88033c98u + (uint32_t)character * 4u;
    for (unsigned i = 0; i < 4; ++i) {
        uint8_t v;
        if (!byte(&r, 0x88006848u, root + i, read, context, &v)) {
            return r;
        }
        pointer |= (uint32_t)v << (8u * i);
    }
    int32_t frame = signed_byte(o->frame);
    int32_t group = signed_half((uint16_t)o->group_34);
    uint8_t end;
    if (!byte(&r, 0x8800685cu, pointer - 2u, read, context, &end)) {
        return r;
    }
    bool glow = character == 6u || character == 7u;
    if (glow) {
        o->glow = (uint8_t)group; /* SB6874, before transition tests. */
    }
    if (!(working & 0x80u)) {
        if (group != 11) {
            group = 11;
            frame = (int32_t)end + 1;
            o->group_34 = (o->group_34 & UINT32_C(0xffff0000)) | 11u; /* SH6898. */
            if (glow) {
                o->glow = 11;
            }
        }
        if (frame == 1) {
            r.status = KI_CPU_AI_CROUCH_IDLE_HANDOFF;
            r.source_address = 0x880066f8u;
            return r;
        }
        frame -= 2;
    }
    if (frame != (int32_t)end && group != 10 && group == 11) {
        o->frame = (uint8_t)(frame + 1); /* SB at 68D8. */
        o->timer = 1;                    /* 101 - 100 at 67E0..67E8. */
    } else {
        uint8_t count, increment;
        if (!byte(&r, 0x880068e4u, pointer - 1u, read, context, &count)) {
            return r;
        }
        if (!byte(&r, 0x880068e8u, pointer - 3u, read, context, &increment)) {
            return r;
        }
        uint32_t phase = (uint32_t)signed_half(o->phase) + (uint32_t)increment;
        uint32_t threshold = (uint32_t)count << 8;
        if (signed_word(phase) >= signed_word(threshold)) {
            phase -= threshold;
        }
        o->phase = (uint16_t)phase;                /* SH 6908, before the indexed read. */
        uint32_t address = pointer + (phase >> 8); /* SRL of the whole register at 690C. */
        uint8_t pose;
        if (!byte(&r, 0x88006914u, address, read, context, &pose)) {
            return r;
        }
        o->frame = pose;                                          /* SB6920. */
        o->group_34 = (o->group_34 & UINT32_C(0xffff0000)) | 10u; /* SH692C. */
        if (glow) {
            o->glow = 10; /* SB6940 jump delay. */
        }
        o->timer = 0; /* 100 - 100 at 67E0..67E8. */
    }
    r.status = KI_CPU_AI_CROUCH_RETURNED;
    r.source_address = 0x880067ecu;
    return r;
}
