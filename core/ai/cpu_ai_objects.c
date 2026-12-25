/* The nearest-object scan declared in cpu_ai_objects.h. */

#include "core/ai/cpu_ai_objects.h"
#include <assert.h>

static uint32_t address(unsigned index, uint8_t offset) {
    return 0x8808bc00u + index * 0x100u + offset;
}

static bool load(const KiCpuAiObjectsContext *ctx, unsigned index, uint8_t offset, unsigned width,
                 uint32_t source, uint32_t *value, KiCpuAiObjectsResult *result) {
    if (!ctx->read_field || !ctx->read_field(ctx->read_context, index, offset, width, value)) {
        result->status = ctx->read_field ? KI_CPU_AI_OBJECTS_UNSUPPORTED_READ
                                         : KI_CPU_AI_OBJECTS_UNSUPPORTED_CONTEXT;
        result->source_address = source;
        result->read_address = address(index, offset);
        return false;
    }
    if (width == 1) {
        *value &= 255u;
    }
    return true;
}

static uint32_t shift8(uint32_t value) {
    /* SRA after SUBU: wrap first, then fill the top 8 bits with the sign. */
    return (value >> 8) | ((value & 0x80000000u) ? 0xff000000u : 0u);
}

static bool signed_less(uint32_t left, uint32_t right) {
    return (left ^ 0x80000000u) < (right ^ 0x80000000u);
}

KiCpuAiObjectsResult ki_cpu_ai_objects_scan(const KiCpuAiObjectsContext *ctx) {
    assert(ctx && ctx->self_slot < 2);
    KiCpuAiObjectsResult result = {0};
    if (!ctx->record) {
        result.status = KI_CPU_AI_OBJECTS_UNSUPPORTED_CONTEXT;
        result.source_address = 0x8800fe6cu;
        result.read_address = 0x88089cc8u + ctx->self_slot * 0x20u + 0x0eu;
        return result;
    }
    uint32_t radius = ctx->record->bytes[0x0e]; /* fe6c before size/pool reads. */
    if (!ctx->opponent_size) {
        result.status = KI_CPU_AI_OBJECTS_UNSUPPORTED_CONTEXT;
        result.source_address = 0x8800fe70u;
        result.read_address = 0x88088518u;
        return result;
    }
    radius += *ctx->opponent_size;
    result.radius_squared = radius * radius;
    result.nearest = result.second = KI_CPU_AI_OBJECT_SENTINEL;
    for (unsigned index = 2; index < 32; ++index) {
        uint32_t value, object, self, facing;
        if (!load(ctx, index, 0, 1, 0x8800fea0u, &value, &result)) {
            return result;
        }
        if (value != 0x12) {
            continue;
        }
        if (!load(ctx, index, 0x61, 1, 0x8800feb0u, &value, &result)) {
            return result;
        }
        if (value == 0x14 || value == 0x15) {
            continue;
        }
        if (!load(ctx, index, 0x54, 1, 0x8800fec8u, &value, &result)) {
            return result;
        }
        if (value == ctx->self_slot) {
            continue;
        }
        if (!load(ctx, index, 0x68, 4, 0x8800fed4u, &object, &result) ||
            !load(ctx, ctx->self_slot, 0x68, 4, 0x8800fed8u, &self, &result) ||
            !load(ctx, index, 0x24, 1, 0x8800fee0u, &facing, &result)) {
            return result;
        }
        if (facing & 0x80u) {
            facing |= 0xffffff00u; /* LB sign extension. */
        }
        if (((self - object) ^ facing) & 0x80000000u) {
            continue;
        }
        if (!load(ctx, index, 0x8a, 1, 0x8800fef0u, &value, &result)) {
            return result;
        }
        if (value == 0x0c) {
            result.marker = 0x0c;
        }
        if (!load(ctx, index, 4, 4, 0x8800ff04u, &object, &result) ||
            !load(ctx, ctx->self_slot, 4, 4, 0x8800ff08u, &self, &result)) {
            return result;
        }
        uint32_t q0 = shift8(object - self);
        uint32_t square0 = q0 * q0; /* Low 32 bits of MULT, including negatives. */
        if (!load(ctx, index, 8, 4, 0x8800ff18u, &object, &result) ||
            !load(ctx, ctx->self_slot, 8, 4, 0x8800ff1cu, &self, &result)) {
            return result;
        }
        uint32_t q1 = shift8(object - self);
        uint32_t distance = square0 + q1 * q1;
        if (!signed_less(result.nearest, distance)) {
            result.second = result.nearest;
            result.nearest = distance;
        } else if (!signed_less(result.second, distance)) {
            result.second = distance;
        }
    }
    result.source_address = 0x8800ff74u; /* JR with S5=T3 in ff78 delay slot. */
    return result;
}
