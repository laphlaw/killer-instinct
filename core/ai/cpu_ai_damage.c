/* The damage prefix declared in cpu_ai_damage.h. */

#include "core/ai/cpu_ai_damage.h"

static bool load(const KiCpuAiDamageContext *ctx, KiCpuAiDamageResult *r, uint32_t pc,
                 uint32_t address, unsigned width, uint32_t *value) {
    r->reads[r->read_count++] = (KiCpuAiDamageReadEvent){address, pc, width};
    if (!ctx->read || !ctx->read(ctx->read_context, address, width, value)) {
        r->source_address = pc;
        r->read_address = address;
        return false;
    }
    if (width == 1) {
        *value &= 255u;
    }
    return true;
}

KiCpuAiDamageResult ki_cpu_ai_damage_prefix(const KiCpuAiDamageContext *ctx) {
    KiCpuAiDamageResult r = {0};
    if (!ctx || (ctx->victim_actor != 0x8808bc00u && ctx->victim_actor != 0x8808bd00u)) {
        return r;
    }
    r.raw_a2 = ctx->base_word;
    uint32_t range, value, fraction = 0;
    if (!load(ctx, &r, 0x88009968u, ctx->response_address + 2u, 1, &range)) {
        return r;
    }
    if (range) {
        if (!load(ctx, &r, 0x88009978u, 0x8808f5f7u, 1, &value)) {
            return r;
        }
        fraction = ctx->random_remainder_word; /* 0997C MFHI before the flag branch. */
        if (!value && !load(ctx, &r, 0x8800998cu, 0x8808f5f3u, 1, &value)) {
            return r;
        }
        if (value) {
            /* 099A8 executes in the branch delay slot for both victim slots. */
            if (!load(ctx, &r, 0x880099a8u, 0x8808f5f7u, 1, &value)) {
                return r;
            }
            if (ctx->victim_actor != 0x8808bc00u &&
                !load(ctx, &r, 0x880099b0u, 0x8808f5f3u, 1, &value)) {
                return r;
            }
            if (value) {
                uint32_t level, second_range;
                if (!load(ctx, &r, 0x880099c0u, 0x8808dc2cu, 1, &level)) {
                    return r;
                }
                uint32_t weight = level * 5u + 6u;
                uint32_t first = fraction * (256u - weight); /* Low 32 bits of MULT. */
                if (!load(ctx, &r, 0x880099dcu, ctx->response_address + 2u, 1, &second_range)) {
                    return r;
                }
                fraction = (first + (second_range << 8) * weight) >> 8;
            }
        }
    }
    r.raw_a2 = (ctx->base_word << 8) + fraction;
    r.raw_a2 += r.raw_a2 >> 2;
    uint32_t attacker = ctx->victim_actor == 0x8808bc00u ? 0x8808bd00u : 0x8808bc00u;
    if (!load(ctx, &r, 0x88009a28u, attacker + 0xe4u, 1, &value)) {
        return r;
    }
    if (value >= 15u) {
        r.raw_a2 <<= 1;
    }
    if (!load(ctx, &r, 0x88009a40u, 0x88088578u, 4, &value)) {
        return r;
    }
    if (value == ctx->victim_actor) {
        if (!load(ctx, &r, 0x88009a50u, 0x8808dc2eu, 1, &value)) {
            return r;
        }
        int adjustment = value < 128u ? (int)value : (int)value - 256;
        r.raw_a2 += r.raw_a2 >> (adjustment < 11 ? 2 : 1);
    }
    r.complete = true;
    r.source_address = 0x88009a6cu;
    return r;
}
