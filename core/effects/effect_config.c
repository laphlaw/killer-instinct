/* The DIP-switch configuration sampler declared in effect_config.h. */

#include "core/effects/effect_config.h"

static KiEffectConfigResult missing(uint32_t pc, uint32_t address) {
    return (KiEffectConfigResult){
        .status = KI_EFFECT_CONFIG_MISSING_READ, .source_pc = pc, .read_address = address};
}

KiEffectConfigResult ki_effect_config_sample_checked(KiEffectConfig *config,
                                                     const KiEffectConfigBorrow *borrow) {
    if (!config) {
        return (KiEffectConfigResult){.status = KI_EFFECT_CONFIG_BAD_CONTEXT,
                                      .source_pc = 0x88000398u};
    }
    uint8_t first, second;
    uint32_t word;
    if (!borrow || !borrow->read_dsw_byte ||
        !borrow->read_dsw_byte(borrow->context, 0x8800039cu, &first)) {
        return missing(0x8800039cu, 0xb00000a0u);
    }
    config->dc20 = (uint8_t)(first & 3u); /*003A8 ANDI;003AC SB.*/
    if (!borrow->read_dsw_byte(borrow->context, 0x880003b4u, &second)) {
        return missing(0x880003b4u, 0xb00000a0u);
    }
    if (!borrow->read_word_6208 || !borrow->read_word_6208(borrow->context, &word)) {
        return missing(0x880003bcu, 0x88086208u);
    }
    config->dc21 = (uint8_t)((second ^ 0x20u) & 0x20u); /*003C0/C4;003C8 SB.*/
    return (KiEffectConfigResult){
        .status = KI_EFFECT_CONFIG_COMPLETE, .source_pc = 0x880003ccu, .word_6208 = word};
}
