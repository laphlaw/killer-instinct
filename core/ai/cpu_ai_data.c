/* Looks up arcade AI data bytes in the generated banks. */

#include "core/ai/cpu_ai_data.h"
#include "core/combat/commands.h"
#include "core/stages.h"
#include "build/generated/cpu_ai_data.h"

bool ki_cpu_ai_data_read_byte(void *context, uint32_t address, uint8_t *value) {
    (void)context;
    if (!value) {
        return false;
    }
    for (unsigned i = 0; i < KI_ORIGINAL_CPU_AI_BANK_COUNT; ++i) {
        const KiOriginalCpuAiDataBank *bank = &ki_original_cpu_ai_banks[i];
        uint32_t offset = address - bank->original_address;
        if (offset < bank->size) {
            *value = bank->bytes[offset];
            return true;
        }
    }
    return ki_commands_read_permission_byte(address, value);
}

const int32_t (*ki_cpu_ai_castle_actors(void))[6] {
    return ki_cpu_ai_castle_setup;
}

const int32_t (*ki_cpu_ai_flat_actors(unsigned stage))[6] {
    switch (stage) {
    case KI1_STAGE_TIGER_SHRINE:
        return ki_cpu_ai_shrine_setup;
    case KI1_STAGE_ALTAR:
        return ki_cpu_ai_altar_setup;
    case KI1_STAGE_LAVA_BRIDGE:
        return ki_cpu_ai_lava_setup;
    case KI1_STAGE_INDUSTRIAL_WAREHOUSE:
        return ki_cpu_ai_warehouse_setup;
    default:
        return NULL;
    }
}

const int32_t *ki_cpu_ai_rooftop_sweep(void) {
    return ki_rooftop_sweep;
}
