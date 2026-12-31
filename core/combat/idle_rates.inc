/* Per-bout animation rates (0x8800e568..e590); see
 * ki_combat_pair_rates_initialize_checked.
 * Private implementation included by ../combat.c. */
KiCombatPairRatesResult ki_combat_pair_rates_initialize_checked(KiCombatRuntime *runtime,
                                                                KiSimulation *simulation,
                                                                KiCombatRead625D read_625d,
                                                                void *context) {
    if (!runtime || !simulation) {
        return (KiCombatPairRatesResult){.status = KI_COMBAT_PAIR_RATES_BAD_CONTEXT,
                                         .source_address = 0x8800e568u};
    }
    uint8_t mode;
    if (!read_625d || !read_625d(context, &mode)) {
        return (KiCombatPairRatesResult){.status = KI_COMBAT_PAIR_RATES_MISSING_625D,
                                         .source_address = 0x8800e568u};
    }
    uint32_t rate = mode ? 0x01400140u : 0x00d000d0u;
    /* SW at E584, then E588; +40/42 are halfword fields here. */
    simulation->fighters[0].motion_rate = (uint16_t)rate;
    simulation->fighters[0].script_rate = (uint16_t)(rate >> 16);
    runtime->base_rate[0] = rate;
    /* Source SW E58C then E590. No reader/provider is called between stores. */
    simulation->fighters[1].motion_rate = (uint16_t)rate;
    simulation->fighters[1].script_rate = (uint16_t)(rate >> 16);
    runtime->base_rate[1] = rate;
    return (KiCombatPairRatesResult){
        .status = KI_COMBAT_PAIR_RATES_COMPLETE, .next_source_pc = 0x8800e594u, .rate_word = rate};
}
