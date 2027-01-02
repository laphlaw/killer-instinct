/* Fighter bytecode interpreter and width-sensitive original actor field writes.
 * Private implementation included by ../combat.c; do not compile separately. */

/* 07E50..78 sets 622D on both entries and preserves nonzero clock words,
 * including high-byte-only values. */
static void publish_finishing_clock(KiCombatRuntime *runtime, KiSimulation *simulation,
                                    const KiCombatHooks *hooks) {
    runtime->finishing.hold = 255;
    if (simulation->stage == KI1_STAGE_CASTLE_ROOFTOP) {
        simulation->stage_turn_ticks = 255;
    }
    if (hooks && hooks->match_clock && !*hooks->match_clock) {
        *hooks->match_clock = 1;
    }
}

/* Script writes to actor fields keep their byte and halfword widths,
 * including resets of the neighbouring byte. */
static void write_command_byte(KiActorCommands *commands, unsigned off, unsigned value) {
    switch (off) {
    case 0x1d:
        commands->hit_action = value;
        break;
    case 0x1e:
        commands->action = value;
        break;
    case 0x2d:
        commands->previous_reaction = value;
        break;
    case 0x47:
        commands->received_metadata = value;
        break;
    case 0x8a:
        commands->attack_class = value;
        break;
    case 0xaa:
        commands->priority = value;
        break;
    case 0x8d:
        commands->hits = value;
        break;
    case 0x91:
        commands->finish = value;
        break;
    case 0xa4:
        commands->invulnerability = value;
        break;
    case 0xa9:
        commands->pending = value;
        break;
    case 0xab:
        commands->pending_metadata = value;
        break;
    case 0xb8:
        commands->combo = value;
        break;
    case 0xb9:
        commands->links = value;
        break;
    case 0xbb:
        commands->charge_count = value;
        break;
    case 0xba:
        commands->absorb_enabled = value;
        break;
    case 0xf5:
        commands->absorb_overflow = value;
        break;
    case 0x96:
        commands->resource_hidden = value;
        break;
    case 0x8e:
        commands->glow_override = value < 14 ? value + 1 : 0;
        break;
    case 0x95:
        commands->render_flags = value;
        break;
    case 0x97:
        commands->glow_phase = value;
        break;
    case 0xc0:
        commands->attack = value;
        break;
    case 0xcc:
        commands->defense = value;
        break;
    case 0xf9:
        commands->afterimage = value;
        break;
    case 0x26:
        commands->ultra_score_ticks = value;
        break;
    case 0xdc:
        commands->state_dc = value;
        break;
    case 0xce:
        commands->body_clip_mode = value;
        break;
    case 0xff:
        commands->selection_ff = value;
        break;
    }
}

/* arcade +0xF4: byte stores from 0682C/06D30. A halfword store covers +F4/F5;
 * check that the value fits before writing either byte. */
static bool write_reaction_ticks(KiCombatRuntime *runtime, unsigned player, unsigned opcode,
                                 unsigned offset, unsigned value, bool source_call) {
    if (source_call && opcode == 1 && offset == 0xf3) {
        return false;
    }
    if (offset == 0xf4) {
        runtime->reaction_ticks[player] = (uint8_t)value;
        if (opcode == 1) {
            runtime->commands[player].absorb_overflow = 0;
        }
    } else if (opcode == 1 && offset == 0xf3) {
        runtime->reaction_ticks[player] = 0; /* Upper byte of +F3/F4; +F3 isn't kept. */
    }
    return true;
}

/* Only these recovered support stops have precise outer raw diagnostics. */
static bool vm_source_support_stop(uint32_t error) {
    switch (error) {
    case 0x88006a74u:
    case 0x88007548u:
    case 0x880075a8u:
    case 0x880067a8u:
    case 0x880067acu:
    case 0x880067c4u:
    case 0x88006a20u:
    case 0x88007984u:
    case 0x88007988u:
    case 0x88007994u:
    case 0x880079a8u:
    case 0x880075d4u:
    case 0x880075e0u:
    case 0x880077a4u:
    case 0x880077c0u:
    case 0x880077ccu:
    case 0x88007228u:
    case 0x88007238u:
    case 0x88007248u:
    case 0x8800725cu:
    case 0x88007278u:
    case 0x88007348u:
    case 0x88007364u:
    case 0x8800721cu:
    case 0x880077d8u:
    case 0x880077e8u:
    case 0x88007d9cu:
    case 0x88007ee4u:
    case 0x88007f5cu:
    case 0x88007f70u:
    case 0x88007f80u:
    case 0x880069d8u:
    case 0x880069f0u:
    case 0x88006b8cu:
    case 0x88006ba0u:
    case 0x8800681cu:
    case 0x88006820u:
    case 0x8800682cu:
    case 0x88006d20u:
    case 0x88006d24u:
    case 0x88006d30u:
    case 0x88006a24u:
    case 0x88006adcu:
    case 0x88006ae8u:
    case 0x88007570u:
    case 0x88007594u:
    case 0x8800669cu:
    case 0x880066f8u:
    case 0x88007928u:
    case 0x88007930u:
    case 0x88007940u:
    case 0x88007610u:
    case 0x88007628u:
    case 0x88007654u:
    case 0x88007778u:
    case 0x8800777cu:
    case 0x88007784u:
    case 0x88007664u:
    case 0x88007670u:
    case 0x88007678u:
    case 0x88007680u:
    case 0x880076a4u:
    case 0x880076a8u:
    case 0x880076acu:
    case 0x880076b4u:
    case 0x8800767cu:
    case 0x880076e4u:
    case 0x88007704u:
    case 0x880076ecu:
    case 0x880077fcu:
    case 0x88007820u:
    case 0x88007814u:
    case 0x88007834u:
    case 0x88003d94u:
    case 0x88003d98u:
    case 0x88003dacu:
    case 0x88003db0u:
    case 0x88003ddcu:
    case 0x88003de8u:
    case 0x88003decu:
    case 0x88003e00u:
    case 0x88003e18u:
    case 0x88003e28u:
    case 0x88003e38u:
    case 0x88003e44u:
        return true;
    default:
        return false;
    }
}

/* Call-local checked reader used only within this translation unit. */
typedef struct {
    KiCpuAiHintReadByte read_byte;
    void *read_context;
} KiCombatVmReadContext;

static bool vm_read_byte(const KiCombatVmReadContext *context, uint32_t address, uint8_t *value) {
    if (context && context->read_byte) {
        return context->read_byte(context->read_context, address, value);
    }
    return resident_script_byte(address, value);
}

/* Source LW availability is checked into a local word; a failed byte never
 * publishes a partial target or supplies zero. Context is immutable script data. */
static bool vm_read_word(const KiCombatVmReadContext *context, uint32_t address, uint32_t *value,
                         uint32_t *missing_address) {
    uint32_t word = 0;
    for (unsigned i = 0; i < 4; ++i) {
        uint8_t byte;
        if (!vm_read_byte(context, address + i, &byte)) {
            *missing_address = address + i;
            return false;
        }
        word |= (uint32_t)byte << (8u * i);
    }
    *value = word;
    return true;
}

/* Source LH availability is atomic before its result reaches SH60. */
static bool vm_read_half(const KiCombatVmReadContext *context, uint32_t address, uint16_t *value,
                         uint32_t *missing_address) {
    /* Aligned source LH domain; unsupported address, not a hardware trap. */
    if (address & 1u) {
        *missing_address = address;
        return false;
    }
    uint16_t half = 0;
    for (unsigned i = 0; i < 2; ++i) {
        uint8_t byte;
        if (!vm_read_byte(context, address + i, &byte)) {
            *missing_address = address + i;
            return false;
        }
        half |= (uint16_t)((uint16_t)byte << (8u * i));
    }
    *value = half;
    return true;
}

/* The raw interpreter's arcade sound calls. The local A1 can hold the side
 * while +20 still holds the old script. A RETURNED result must mean the call
 * really returned through its JR, not merely that a sound was selected. */
static bool vm_sound_prefix(const KiCombatSoundCalls *b, KiCombatSoundPrefix field, unsigned slot,
                            uint32_t pc, uint32_t address, uint8_t *out,
                            KiCharacterSoundCallResult *r) {
    *r = (KiCharacterSoundCallResult){.status = KI_SOUND_CALL_STOPPED,
                                      .stop = KI_SOUND_CALL_PREFIX,
                                      .source_pc = pc,
                                      .read_address = address,
                                      .read_width = 1};
    return b->read_prefix8 && b->read_prefix8(b->prefix_context, field, slot, out);
}

static bool vm_sound_consume(const KiCombatSoundCalls *b, const KiCharacterSoundCallRequest *q,
                             KiCharacterSoundCallResult *r) {
    *r = (KiCharacterSoundCallResult){.status = KI_SOUND_CALL_STOPPED,
                                      .stop = KI_SOUND_CALL_CALLBACK,
                                      .source_pc = q->source_jal};
    if (!b->consume) {
        return false;
    }
    *r = b->consume(b->consume_context, q);
    if (r->status == KI_SOUND_CALL_RETURNED_SILENT ||
        r->status == KI_SOUND_CALL_RETURNED_SUPPRESSED) {
        if (r->source_pc == 0x88003f5cu) {
            return true;
        }
        /* A call that reached the sound hardware did not return; stop. */
        *r = (KiCharacterSoundCallResult){.status = KI_SOUND_CALL_STOPPED,
                                          .stop = KI_SOUND_CALL_BAD_CONTEXT,
                                          .source_pc = q->source_jal};
        return false;
    }
    /* Accept only stops at the call's known arcade addresses. */
    if (r->status == KI_SOUND_CALL_STOPPED) {
        switch (r->source_pc) {
        case 0x88003d94u:
        case 0x88003d98u:
        case 0x88003dacu:
        case 0x88003db0u:
        case 0x88003ddcu:
        case 0x88003de8u:
        case 0x88003decu:
        case 0x88003e00u:
        case 0x88003e18u:
        case 0x88003e28u:
        case 0x88003e38u:
        case 0x88003e44u:
            return false;
        default:
            break;
        }
    }
    /* Any other result is treated as a bad context, so the actor still
     * records the stop and does not retry. */
    *r = (KiCharacterSoundCallResult){.status = KI_SOUND_CALL_STOPPED,
                                      .stop = KI_SOUND_CALL_BAD_CONTEXT,
                                      .source_pc = q->source_jal};
    return false;
}

static bool vm_sound_caller(KiCombatRuntime *runtime, const KiCombatSoundCalls *b,
                            const KiCombatVmReadContext *context, unsigned player, unsigned opcode,
                            uint32_t *cursor, KiCharacterSoundCallResult *r) {
    uint32_t old = *cursor, next = old + 4u, missing = 0;
    uint16_t operand;
    uint8_t byte, character = 0;
    KiCharacterSoundCallRequest q = {.physical_slot = player, .source_a1 = old};
#define SOUND_PREFIX(field, slot, pc, addr, out)                                                   \
    do {                                                                                           \
        if (!vm_sound_prefix(b, (field), (slot), (pc), (addr), (out), r))                          \
            return false;                                                                          \
    } while (0)
#define SOUND_OPERAND(pc)                                                                          \
    do {                                                                                           \
        if (!vm_read_half(context, old + 2u, &operand, &missing)) {                                \
            *r = (KiCharacterSoundCallResult){.status = KI_SOUND_CALL_STOPPED,                     \
                                              .stop = KI_SOUND_CALL_OPERAND,                       \
                                              .source_pc = (pc),                                   \
                                              .read_address = missing,                             \
                                              .read_width = 2};                                    \
            return false;                                                                          \
        }                                                                                          \
    } while (0)
    if (opcode == 44u || opcode == 63u) {
        *cursor = opcode == 44u ? player : player ^ 1u;
        SOUND_PREFIX(KI_SOUND_PREFIX_9F10, player, 0x88007664u, 0x88089f10u, &byte);
        if (!byte) {
            SOUND_PREFIX(KI_SOUND_PREFIX_ACTOR_E4, player, 0x88007670u, 0x8808bce4u + player * 256u,
                         &byte);
        }
        SOUND_PREFIX(KI_SOUND_PREFIX_FIGHTER_00, player, 0x88007678u, 0x8808bc00u + player * 256u,
                     &character);
        SOUND_OPERAND(0x88007680u);
        q = (KiCharacterSoundCallRequest){.kind = KI_SOUND_CALL_SELECTOR,
                                          .physical_slot = player,
                                          .original_character = character,
                                          .command = operand,
                                          .source_a1 = *cursor,
                                          .source_jal = 0x8800767cu,
                                          .return_pc = 0x88007684u};
    } else if (opcode == 48u) {
        if (player) {
            SOUND_PREFIX(KI_SOUND_PREFIX_DEAD_BE00, 2, 0x880076a4u, 0x8808be00u, &byte);
        } else {
            SOUND_PREFIX(KI_SOUND_PREFIX_FIGHTER_00, 1, 0x880076a4u, 0x8808bd00u, &character);
        }
        if (player) {
            SOUND_PREFIX(KI_SOUND_PREFIX_FIGHTER_00, 0, 0x880076a8u, 0x8808bc00u, &character);
        }
        SOUND_OPERAND(0x880076acu);
        *cursor = player ^ 1u;
        q = (KiCharacterSoundCallRequest){.kind = KI_SOUND_CALL_SELECTOR,
                                          .physical_slot = player,
                                          .original_character = character,
                                          .command = operand,
                                          .source_a1 = *cursor,
                                          .source_jal = 0x880076b4u,
                                          .return_pc = 0x880076bcu};
    } else {
        SOUND_OPERAND(opcode == 45u ? 0x880076e4u : opcode == 56u ? 0x88007704u : 0x880077fcu);
        q.kind = KI_SOUND_CALL_DIRECT;
        q.command = operand;
        q.source_jal = opcode == 51u ? 0x88007814u : 0x880076ecu;
        q.return_pc = opcode == 51u ? 0x8800781cu : 0x880076f4u;
        if (opcode == 56u) {
            q.command += player * 2000u;
        }
        if (opcode == 51u && operand != 65u) {
            q.command += 4000u;
        }
    }
    if (!vm_sound_consume(b, &q, r)) {
        return false;
    }
    if (opcode == 51u) {
        SOUND_OPERAND(0x88007820u); /* Mandatory fresh load, including GP0. */
        q.command = operand + (player && operand != 65u ? 2000u : 0u);
        q.source_jal = 0x88007834u;
        q.return_pc = 0x8800783cu;
        if (!vm_sound_consume(b, &q, r)) {
            return false;
        }
        runtime->announcer.suppression = 70; /* SB07844, only after both returns. */
    }
    *cursor = next;
    return true;
#undef SOUND_PREFIX
#undef SOUND_OPERAND
}

/* Checked stores to the 32-bit +34 word. A SH can write +34/35 or +36/37; an
 * odd address or a store crossing into another field stops before either
 * byte. Returns 0 for stores outside +34, which take the usual path. The
 * ordinary interpreter shares this writer for the indexed +34 stores. */
static int vm_group34_store(KiCombatRuntime *runtime, unsigned player, unsigned opcode,
                            unsigned offset, unsigned value) {
    unsigned width = opcode == 1u ? 2u : 1u;
    if (offset >= 0x38u || offset + width <= 0x34u) {
        return 0;
    }
    if (offset < 0x34u || offset + width > 0x38u || (width == 2u && (offset & 1u))) {
        return -1;
    }
    unsigned shift = (offset - 0x34u) * 8u;
    uint32_t mask = (width == 2u ? UINT32_C(0xffff) : UINT32_C(0xff)) << shift;
    KiCombatState *owner = &runtime->players[player];
    owner->group = ((uint32_t)owner->group & ~mask) | ((uint32_t)value << shift);
    return 1;
}

/* Opcode 47 writes only these group bytes. It reads after both operand reads;
 * a signed LB plus an unsigned LBU, floored at zero, then stored with SB. */
static int vm_group34_add(KiCombatRuntime *runtime, unsigned player, unsigned offset,
                          unsigned raw_delta) {
    if (offset < 0x34u || offset >= 0x38u) {
        return 0;
    }
    unsigned shift = (offset - 0x34u) * 8u;
    KiCombatState *owner = &runtime->players[player];
    uint32_t group = owner->group;
    int delta = raw_delta < 0x80u ? (int)raw_delta : (int)raw_delta - 0x100;
    int value = (int)((group >> shift) & 0xffu) + delta;
    uint32_t byte = value < 0 ? 0u : (uint8_t)value;
    owner->group = (group & ~(UINT32_C(0xff) << shift)) | (byte << shift);
    return 1;
}

/* Opcode 42 needs +34 as it is at this point in the script, which the game
 * does not track, so it is read through a hook. The registration at +16 comes
 * before +2C and +B0; a transfer clears +B0, then +16. */
static bool vm_guard_register(KiCombatRuntime *runtime, const KiCombatHooks *hooks, unsigned player,
                              const KiCombatVmReadContext *context, uint32_t *cursor,
                              uint32_t *source_pc, uint32_t *missing_address) {
    *cursor += 8u;
    uint8_t group;
    *source_pc = 0x880075d4u;
    if (!hooks || !hooks->read_vm_group34 ||
        !hooks->read_vm_group34(hooks->vm_group34_context, player, &group)) {
        *missing_address = 0x8808bc34u + player * 0x100u;
        return false;
    }
    *cursor &= ~3u;
    uint32_t target;
    *source_pc = 0x880075e0u;
    if (!vm_read_word(context, *cursor - 4u, &target, missing_address)) {
        return false;
    }
    KiGuardState *guard = &runtime->guards[player];
    guard->block_group = group;                              /* SB075E4. */
    uint8_t flags = (uint8_t)runtime->players[player].flags; /* LBU075E8. */
    guard->block_script = target;                            /* SW075F0 before the mask/branch. */
    if ((flags & 0xc0u) == 0x40u) {
        *cursor = target;
        guard->block_script = 0;
        guard->block_group = 0; /* SB0760C jump delay. */
    }
    return true;
}

/* Opcode 58: the operands are read before the unaligned +10; the dynamic read
 * at 7994 comes before alignment. Only +BB and +95 can be read here, as in
 * the older interpreter. */
static bool vm_byte_equality(KiCombatRuntime *runtime, unsigned player,
                             const KiCombatVmReadContext *context, uint32_t *cursor,
                             uint32_t *source_pc, uint32_t *missing_address) {
    uint8_t offset, comparison, value;
    *source_pc = 0x88007984u;
    if (!vm_read_byte(context, *cursor + 2u, &offset)) {
        *missing_address = *cursor + 2u;
        return false;
    }
    *source_pc = 0x88007988u;
    if (!vm_read_byte(context, *cursor + 3u, &comparison)) {
        *missing_address = *cursor + 3u;
        return false;
    }
    *cursor += 10u;
    *source_pc = 0x88007994u;
    switch (offset) {
    case 0x95:
        value = runtime->commands[player].render_flags;
        break;
    case 0xbb:
        value = runtime->commands[player].charge_count;
        break;
    default:
        *missing_address = 0x8808bc00u + player * 0x100u + offset;
        return false;
    }
    *cursor &= ~3u;
    if (value == comparison) {
        uint32_t target;
        *source_pc = 0x880079a8u;
        if (!vm_read_word(context, *cursor - 4u, &target, missing_address)) {
            return false;
        }
        *cursor = target;
    }
    return true;
}

/* Opcodes 49 and 50 share 77A0. The halfword at 0x9F12 is read before the
 * cursor advances and before +E4 is written; the fields are checked when
 * reached. A nonzero lock overwrites the old +E4 before its width check. */
static bool vm_finisher_target(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                               unsigned player, const KiCombatVmReadContext *context,
                               uint32_t *cursor, uint32_t *source_pc, uint32_t *missing_address) {
    *source_pc = 0x880077a4u;
    if (!hooks || !hooks->finishing_locks) {
        *missing_address = 0x88089f12u;
        return false;
    }
    uint16_t lock =
        (uint16_t)hooks->finishing_locks[2] | (uint16_t)((uint16_t)hooks->finishing_locks[3] << 8);
    *cursor = (*cursor + 8u) & ~3u;
    KiVitalState *vitals = &runtime->vitals[player];
    uint32_t actor = 0x8808bc00u + player * 0x100u;
    if (lock) {
        vitals->danger = 1; /* SB77BC before LBU77C0. */
    }
    *source_pc = 0x880077c0u;
    if (vitals->danger > UINT8_MAX) {
        *missing_address = actor + 0xe4u;
        return false;
    }
    if (!vitals->danger) {
        *source_pc = 0x880077ccu;
        if (vitals->second_bar > UINT8_MAX) {
            *missing_address = actor + 0x8fu;
            return false;
        }
        if (vitals->second_bar) {
            return true;
        }
    }
    *source_pc = 0x880077d8u;
    if (vitals->life_q8 > UINT16_MAX) {
        *missing_address = actor + 0x54u;
        return false;
    }
    if (vitals->life_q8) {
        return true;
    }
    uint32_t target;
    *source_pc = 0x880077e8u;
    if (!vm_read_word(context, *cursor - 4u, &target, missing_address)) {
        return false;
    }
    *cursor = target;
    return true;
}

/* Opcodes 24, 59, 83 and 76 read no operands. Actor flags are the low byte of
 * +2C; the 0x80/0xC0 tests ignore the higher bits. Life and bar are read
 * only where the arcade reads them, as a halfword and a byte. A value too
 * wide for its field stops the script; the arcade would not fault there. */
static bool vm_conditional_target(KiCombatRuntime *runtime, unsigned player, unsigned opcode,
                                  const KiCombatVmReadContext *context, uint32_t *cursor,
                                  uint32_t *source_pc, uint32_t *missing_address) {
    assert(opcode == 24 || opcode == 59 || opcode == 83 || opcode == 76);
    bool taken;
    uint32_t target_pc;
    const KiVitalState *vitals = &runtime->vitals[player];
    uint32_t actor = 0x8808bc00u + player * 0x100u;
    if (opcode == 24 || opcode == 59) {
        *source_pc = opcode == 24 ? 0x88007204u : 0x880071f8u;
        uint8_t flags = (uint8_t)runtime->players[player].flags;
        taken = (flags & (opcode == 24 ? 0x80u : 0xc0u)) != 0;
        *cursor = (*cursor + 8u) & ~3u;
        target_pc = 0x8800721cu;
    } else if (opcode == 83) {
        *cursor = (*cursor + 8u) & ~3u;
        *source_pc = 0x880077d8u;
        if (vitals->life_q8 > UINT16_MAX) {
            *missing_address = actor + 0x54u;
            return false;
        }
        taken = vitals->life_q8 == 0;
        target_pc = 0x880077e8u;
    } else {
        *source_pc = 0x88007f5cu;
        if (vitals->life_q8 > UINT16_MAX) {
            *missing_address = actor + 0x54u;
            return false;
        }
        uint16_t life = (uint16_t)vitals->life_q8;
        *cursor = (*cursor + 8u) & ~3u;
        taken = true;
        if (!life) {
            *source_pc = 0x88007f70u;
            if (vitals->second_bar > UINT8_MAX) {
                *missing_address = actor + 0x8fu;
                return false;
            }
            taken = vitals->second_bar == 0;
        }
        target_pc = 0x88007f80u;
    }
    if (taken) {
        uint32_t target;
        *source_pc = target_pc;
        if (!vm_read_word(context, *cursor - 4u, &target, missing_address)) {
            return false;
        }
        *cursor = target;
    }
    return true;
}

/* 069D4 reads the working input halfword before the mask at 069D8. Its signed
 * LH equals the unsigned value here because it is only ANDed with a byte
 * mask. The raw caller sets the working input before the script and
 * restores it after. Advance and align the local A1 before the LW at 69F0;
 * do not store +20. */
static bool vm_held_branch(KiCombatRuntime *runtime, unsigned player,
                           const KiCombatVmReadContext *context, uint32_t *cursor,
                           uint32_t *source_pc, uint32_t *missing_address) {
    uint16_t held = runtime->input.held[player];
    uint8_t mask;
    *source_pc = 0x880069d8u;
    if (!vm_read_byte(context, *cursor + 2u, &mask)) {
        *missing_address = *cursor + 2u;
        return false;
    }
    *cursor = (*cursor + 10u) & ~3u;
    if (held & mask) {
        uint32_t target;
        *source_pc = 0x880069f0u;
        if (!vm_read_word(context, *cursor - 4u, &target, missing_address)) {
            return false;
        }
        *cursor = target;
    }
    return true;
}

/* 06B8C reads the mask before local advancement; SH60 precedes LW6BA0,
 * and SW64 is in the jump delay. It registers a target without jumping it.
 * The represented upper halfword62 (accumulated presses) remains untouched. */
static bool vm_cancel_register(KiCombatRuntime *runtime, unsigned player,
                               const KiCombatVmReadContext *context, uint32_t *cursor,
                               uint32_t *source_pc, uint32_t *missing_address) {
    uint16_t mask;
    *source_pc = 0x88006b8cu;
    if (!vm_read_half(context, *cursor + 2u, &mask, missing_address)) {
        return false;
    }
    *cursor = (*cursor + 10u) & ~3u;
    runtime->cancels[player].mask = mask;
    uint32_t target;
    *source_pc = 0x88006ba0u;
    if (!vm_read_word(context, *cursor - 4u, &target, missing_address)) {
        return false;
    }
    runtime->cancels[player].script = target;
    return true;
}

/* Opcode 12 at 06A0C first clears +60; 06A10..20 then advance and align the
 * local cursor before the target LW in the delay slot of J 067A8. +20 is
 * stored later with the frame, not here. */
static bool vm_jump_target(KiCombatRuntime *runtime, unsigned player, unsigned opcode,
                           const KiCombatVmReadContext *context, uint32_t *cursor,
                           uint32_t *missing_address) {
    assert(opcode == 7 || opcode == 12);
    if (opcode == 12) {
        runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
    }
    *cursor = (*cursor + 8u) & ~3u;
    uint32_t target;
    if (!vm_read_word(context, *cursor - 4u, &target, missing_address)) {
        return false;
    }
    *cursor = target;
    return true;
}

typedef struct {
    const KiCombatVmReadContext *context;
    const KiCombatAiHintHooks *ai;
} KiCombatVmHintReader;

static bool vm_hint_read(void *v, uint32_t address, uint8_t *value) {
    KiCombatVmHintReader *r = v;
    return r->context ? vm_read_byte(r->context, address, value)
                      : hint_script_byte((void *)r->ai, address, value);
}

typedef enum { VM_NATIVE, VM_SOURCE, VM_LANDING_PREFIX } KiFighterVmEntry;

static void advance_fighter_script_from(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                        KiSimulation *simulation, unsigned player,
                                        const KiInput *input, KiFighterVmEntry entry,
                                        const KiCombatVmReadContext *context,
                                        KiCombatVmResult *diagnostic) {
    KiCombatState *state = &runtime->players[player];
    KiFighter *fighter = &simulation->fighters[player];
    bool source_call = entry == VM_SOURCE;
    const KiCombatWorkHooks *work = combat_work(hooks);
    if (work && work->script) {
        work->script(work->context, player, state, input,
                     state->script == crouch_return_scripts[fighter->character]);
    }
    uint32_t local_cursor = state->script;
    uint32_t stored_script = state->script;
    uint32_t *cursor = source_call ? &local_cursor : &state->script;
    KiCombatVmResult ignored = {0};
    if (!diagnostic) {
        diagnostic = &ignored;
    }
    *diagnostic =
        (KiCombatVmResult){.status = KI_COMBAT_VM_RETURNED, .reads_qualified = source_call};
#define VM_RETURN()                                                                                \
    do {                                                                                           \
        if (state->error && diagnostic->status == KI_COMBAT_VM_RETURNED) {                         \
            diagnostic->status = KI_COMBAT_VM_STOPPED;                                             \
            diagnostic->source_address = state->error;                                             \
        }                                                                                          \
        if (state->error && diagnostic->status == KI_COMBAT_VM_LATCHED)                            \
            diagnostic->source_address = state->error;                                             \
        diagnostic->local_cursor = *cursor;                                                        \
        diagnostic->stored_script = state->script;                                                 \
        return;                                                                                    \
    } while (0)
#define VM_STOP(pc, data)                                                                          \
    do {                                                                                           \
        diagnostic->status = KI_COMBAT_VM_STOPPED;                                                 \
        diagnostic->source_address = (pc);                                                         \
        diagnostic->read_address = (data);                                                         \
        uint32_t stop_source_ = (pc);                                                              \
        state->error = stop_source_ ? stop_source_ : UINT32_MAX;                                   \
        VM_RETURN();                                                                               \
    } while (0)
#define VM_READ(dest, address_, pc)                                                                \
    do {                                                                                           \
        if (source_call) {                                                                         \
            uint8_t byte_;                                                                         \
            if (!vm_read_byte(context, (address_), &byte_))                                        \
                VM_STOP((pc), (address_));                                                         \
            (dest) = byte_;                                                                        \
        } else                                                                                     \
            (dest) = script_byte(player, (address_));                                              \
    } while (0)
    if (!source_call && !state->script && fighter->character == KI_CHARACTER_EYEDOL &&
        (uint8_t)state->group == 0x20) {
        /* F028 zeros the healing script. 06678 enters idle before the pose timer,
         * and 06784 clears +34 so the next AI call can choose another action.
         * Older saves can already be inactive with the canceled group retained. */
        if (state->active) {
            finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
        }
        state->group = 0;
        VM_RETURN();
    }
    if (!source_call && !state->active) {
        VM_RETURN();
    }
    /* A stop keeps earlier effects, including draws. Do not retry the opcode
     * until a new action or reset clears the error. */
    if ((source_call || (hooks && hooks->ai_hints)) && state->error) {
        diagnostic->status = KI_COMBAT_VM_LATCHED;
        VM_RETURN();
    }
    if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) &&
        !ki_combat_ai_hints_ready(hooks->ai_hints, true)) {
        VM_RETURN();
    }
    if (!source_call && !state->script && hooks && hooks->match_clock && !*hooks->match_clock) {
        /* The time-over script clear reaches the 06678 idle entry. */
        finish_action(runtime, hooks, simulation, fighter, state, player, false);
        VM_RETURN();
    }
    /* At 0354C the landing script has replaced the air script, but still
     * needs the incoming air metadata. Only retire an ordinary air script. */
    if (entry == VM_NATIVE && !state->reaction && state->air &&
        (!fighter->airborne || fighter->animation == KI_ANIM_LANDING)) {
        finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
        if (fighter->animation == KI_ANIM_LANDING && !state->active) {
            /* The free landing script takes over from the retired air
             * normal. Publish the same flags as actor_landing_entry. */
            state->flags = 4;
            state->hurt = 1;
        }
        VM_RETURN();
    }
    ++state->age;
    if (source_call && !(*cursor)) {
        /* 06678 takes the idle-entry branch before the timer test. The rest
         * of idle entry, with its RNG, is not run from here. */
        VM_STOP(0x88006678u, 0);
    }
    if (state->timer_q8 >= 256) {
        state->timer_q8 -= 256;
        VM_RETURN();
    }
    for (unsigned guard = 0; guard < 128; guard++) {
        if ((source_call || (hooks && hooks->ai_hints)) && state->error) {
            diagnostic->status = KI_COMBAT_VM_LATCHED;
            VM_RETURN();
        }
        uint32_t address = (*cursor);
        unsigned frame, opcode;
        VM_READ(frame, address, 0x880067a8u);
        VM_READ(opcode, address + 1, 0x880067acu);
        if (work && work->opcode) {
            work->opcode(work->context, player, address, frame, opcode);
        }
        unsigned bank = fighter->character;
        /* Opcode53 changes identity before the old Spinal VM consumes its final idle
         * opcode. The saved character still owns that short continuation. */
        if (runtime->commands[player].morph_character &&
            address >= script_base[KI_CHARACTER_SPINAL] &&
            address < script_base[KI_CHARACTER_SPINAL] + script_size[KI_CHARACTER_SPINAL]) {
            bank = KI_CHARACTER_SPINAL;
        }
        if (!source_call && address - script_base[bank] >= script_size[bank] &&
            !script_shared_contains(address) &&
            !(bank == KI_CHARACTER_EYEDOL && eyedol_ultra_contains(address))) {
            /* A zero script address is not supported either. Keep the error
             * nonzero so the caller sees a stop and does not retry; the
             * script field itself stays zero. */
            state->error = source_call && !address ? UINT32_MAX : address;
            if (!source_call) {
                finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
            }
            VM_RETURN();
        }
        if (frame) {
            (*cursor) += 2;
            if (source_call && raw_motion_half(fighter->script_rate) <= 0) {
                VM_STOP(0x880067c4u, 0);
            }
            state->frame = frame;
            stored_script = *cursor;
            if (source_call) {
                state->script = *cursor; /* SW067D0. */
            }
            state->timer_q8 =
                (state->timer_q8 & 255) +
                (opcode << 16) / (source_call
                                      ? (unsigned)raw_motion_half(fighter->script_rate)
                                      : (fighter->script_rate ? fighter->script_rate : 208)) -
                256;
            if (state->timer_q8 >= 0) {
                VM_RETURN();
            }
            continue;
        }
        if (source_call && hooks && hooks->sound_calls &&
            (opcode == 44u || opcode == 48u || opcode == 63u || opcode == 45u || opcode == 56u ||
             opcode == 51u)) {
            KiCharacterSoundCallResult sound_result;
            bool returned = vm_sound_caller(runtime, hooks->sound_calls, context, player, opcode,
                                            cursor, &sound_result);
            if (hooks->sound_calls->result) {
                *hooks->sound_calls->result = sound_result;
            }
            if (!returned) {
                VM_STOP(sound_result.source_pc, sound_result.read_address);
            }
            continue;
        }
        /* 079bc draws before079c4 reads operand2; this branch must precede
         * generic operand prefetch. The original leaf never reads operand3. */
        if (opcode == 60 && hooks && hooks->ai_hints) {
            const KiCombatAiHintHooks *ai = hooks->ai_hints;
            assert(ki_combat_ai_hints_ready(ai, true));
            KiCpuAiHintOpcode60Result result;
            KiCombatVmHintReader hint_reader = {context, ai};
            KiCpuAiHintReadByte hint_read = source_call ? vm_hint_read : hint_script_byte;
            void *hint_context = source_call ? (void *)&hint_reader : (void *)ai;
            if (ki_combat_ai_hints_checked(ai)) {
                result = ai->opcode60_checked(ai->shared, &runtime->ai_actors[1u - player].hint,
                                              address, hint_read, hint_context, ai->random_checked,
                                              ai->random_context);
            } else {
                result = ai->opcode60(ai->shared, &runtime->ai_actors[1u - player].hint, address,
                                      hint_read, hint_context, ai->random, ai->random_context);
            }
            if (result.status != KI_CPU_AI_HINT_OPCODE60_COMPLETE) {
                diagnostic->read_address = result.read_address;
                state->error = result.source_address;
                VM_RETURN(); /* Keep the consumed draw and stopped PC/actor intact. */
            }
            (*cursor) += 4; /* 067a4, only after successful completion. */
            continue;
        }
        /* 06A24 for fighters: the character is known to be 1..11 here, so the
         * arcade's projectile path (type 18, owner +54) cannot occur. Do the
         * operand 3 reads before the generic prefetch, as the arcade does. */
        if (opcode == 8 && source_call) {
            unsigned radius;
            VM_READ(radius, address + 2, 0x88006a24u);
            if (radius == 255) {
                radius = 300;
            }
            /* Mountain Temple here includes every KI2 stage. */
            if (simulation->stage != KI1_STAGE_BOXING_GYM &&
                simulation->stage != KI1_STAGE_MOUNTAIN_TEMPLE) {
                state->error = 0x88006a74u; /* First world-coordinate load: stages 0/3 only. */
                VM_RETURN();
            }
            const KiFighter *other = &simulation->fighters[1 - player];
            uint32_t target_x = (uint32_t)other->x_q8; /* 06A74..06A80 order. */
            uint32_t source_x = (uint32_t)fighter->x_q8;
            uint32_t target_z = (uint32_t)other->depth_q8 + 68608u;
            uint32_t source_z = (uint32_t)fighter->depth_q8 + 68608u;
            uint32_t dx = (uint32_t)raw_motion_shift(target_x - source_x, 8);
            uint32_t dz = (uint32_t)raw_motion_shift(target_z - source_z, 8);
            uint32_t distance_squared = dx * dx + dz * dz; /* MULT/ADDU low32. */
            if (raw_motion_word(distance_squared) <= (int32_t)(radius * radius)) {
                KiGuardState *other_guard = &runtime->guards[1 - player];
                other_guard->source_air = fighter->shadow_height_q8 != 0; /* 06ACC. */
                other_guard->source = player + 1;                         /* 06AD4 before06AD8. */
                other_guard->held_source = player + 1;
                unsigned packed;
                VM_READ(packed, address + 3, 0x88006adcu);
                other_guard->kind = packed & 15u;
                VM_READ(packed, address + 3, 0x88006ae8u);
                other_guard->ticks = ((packed & 240u) >> 1) + 10;
            }
            (*cursor) += 4;
            continue;
        }
        /* 07538 reads +BC before the optional halfword read at 07548. Only
         * the supported path reads operand 2, after both mask stores. */
        if (opcode == 41 && source_call) {
            if (runtime->commands[player].morph_character) {
                state->command_gate = 0; /* 07558 SB; masks and pendingA9 survive. */
            } else {
                if (!hooks || !hooks->finishing_locks) {
                    state->error = 0x88007548u;
                    VM_RETURN();
                }
                /* arcade 0x9F12 */
                unsigned ultra_mode =
                    (unsigned)hooks->finishing_locks[2] | (unsigned)hooks->finishing_locks[3] << 8;
                if (ultra_mode) {
                    state->command_gate = 0;
                } else {
                    fighter->action_mask = 63; /* 07568 precedes0756C. */
                    fighter->command_mask = 63;
                    unsigned gate;
                    VM_READ(gate, address + 2, 0x88007570u);
                    state->command_gate = gate;
                }
            }
            (*cursor) += 4;
            continue;
        }
        /* 07594 reads operand 2 before 075A8 and never reads operand 3, so
         * this branch skips the generic prefetch. */
        if (opcode == 57 && source_call) {
            unsigned operand;
            VM_READ(operand, address + 2, 0x88007594u);
            uint8_t mode_625c = 0; /* meaning unknown */
            if (operand && (!hooks || !hooks->read_625c ||
                            !hooks->read_625c(hooks->read_625c_context, &mode_625c))) {
                state->error = 0x880075a8u;
                VM_RETURN();
            }
            KiFighter *other = &simulation->fighters[1 - player];
            other->action_mask = operand ? 63 : 0;  /* 07568/075BC. */
            other->command_mask = operand ? 63 : 0; /* 0756C/075C0. */
            if (operand && mode_625c) {
                runtime->players[1 - player].command_gate = 0x4e;
            } else {
                /* 07570 follows both mask stores, including operand0. */
                unsigned gate_mask = operand ? 0x40u : 0;
                VM_READ(operand, address + 2, 0x88007570u);
                runtime->players[1 - player].command_gate = operand | gate_mask;
            }
            (*cursor) += 4;
            continue;
        }
        if (opcode == 84) {
            /* 08130: hold a rising backward attack close to a grounded
             * opponent. Only a frame publishes the interpreter cursor,
             * so the next pass repeats the preceding setup commands. */
            const KiFighter *other = &simulation->fighters[1 - player];
            unsigned height;
            VM_READ(height, address + 3, 0x88008130u);
            uint16_t motion =
                (uint16_t)((uint32_t)fighter->velocity_x_q8 * (uint32_t)fighter->facing);
            if (fighter->shadow_height_q8 <= (int32_t)(height << 8) && fighter->velocity_y_q8 > 0 &&
                raw_motion_half(motion) < 0 && !other->shadow_height_q8) {
                unsigned id = ki_character_original(other->character);
                unsigned radius, distance;
                if (id >= sizeof air_wait_radius) {
                    VM_STOP(0x8800819cu, 0x88033ec1u + id);
                }
                if (source_call && context && context->read_byte) {
                    VM_READ(radius, 0x88033ec1u + id, 0x8800819cu);
                } else {
                    radius = air_wait_radius[id];
                }
                VM_READ(distance, address + 2, 0x880081a8u);
                if ((simulation->separation_distance_q8 >> 8) <= (int32_t)(distance + radius)) {
                    state->timer_q8 = 0; /* 081BC supplies 256 to 067E0. */
                    state->script = stored_script;
                    VM_RETURN();
                }
            }
            *cursor += 4;
            continue;
        }
        if (source_call && opcode == 42) {
            uint32_t source_pc, missing_address;
            if (!vm_guard_register(runtime, hooks, player, context, cursor, &source_pc,
                                   &missing_address)) {
                VM_STOP(source_pc, missing_address);
            }
            continue;
        }
        if (source_call && opcode == 58) {
            uint32_t source_pc, missing_address;
            if (!vm_byte_equality(runtime, player, context, cursor, &source_pc, &missing_address)) {
                VM_STOP(source_pc, missing_address);
            }
            continue;
        }
        if (opcode == 25 || opcode == 26) {
            KiVitalState *vitals = &runtime->vitals[player];
            uint32_t actor = 0x8808bc00u + player * 256u;
            if (opcode == 25) {
                if (source_call && vitals->life_q8 > UINT16_MAX) {
                    VM_STOP(0x88007228u, actor + 0x54u);
                }
                fighter->walk_phase_q8 = 0;
                fighter->push_notice = 0;
                if (!(uint16_t)vitals->life_q8) {
                    if (source_call && vitals->second_bar > UINT8_MAX) {
                        VM_STOP(0x88007238u, actor + 0x8fu);
                    }
                    if ((uint8_t)vitals->second_bar) {
                        const uint8_t *locks = hooks ? hooks->finishing_locks : NULL;
                        if (source_call && !locks) {
                            VM_STOP(0x88007248u, 0x88089f12u);
                        }
                        if (!(locks ? locks[2] || locks[3] : runtime->announcer.ultra_mode)) {
                            enter_danger(runtime, hooks, simulation, player);
                        }
                    }
                }
            }
            /* Both commands read +92 before aligning the local cursor. Only a
             * taken branch reads the target. 07278 precedes the hint call. */
            if (source_call && vitals->danger_ticks > UINT16_MAX) {
                VM_STOP(opcode == 25 ? 0x8800725cu : 0x88007348u, actor + 0x92u);
            }
            *cursor = (address + 8u) & ~3u;
            if ((uint16_t)vitals->danger_ticks < (opcode == 25 ? 300u : 70u)) {
                continue;
            }
            uint32_t target, missing;
            if (source_call) {
                if (!vm_read_word(context, *cursor - 4u, &target, &missing)) {
                    VM_STOP(opcode == 25 ? 0x88007278u : 0x88007364u, missing);
                }
            } else {
                target = script_word(player, *cursor - 4u);
            }
            *cursor = target;
            if (opcode == 25) {
                diagnostic->reads_qualified = false;
                if (!publish_reaction_hint(runtime, hooks, simulation, player)) {
                    state->flags &= ~16u;
                    runtime->commands[player].finish = 1;
                    vitals->half_damage = 1;
                    runtime->commands[player].stun_cooldown = 180;
                }
            }
            continue;
        }
        if (source_call && (opcode == 49 || opcode == 50)) {
            uint32_t source_pc, missing_address;
            if (!vm_finisher_target(runtime, hooks, player, context, cursor, &source_pc,
                                    &missing_address)) {
                VM_STOP(source_pc, missing_address);
            }
            continue;
        }
        if (source_call && (opcode == 24 || opcode == 59 || opcode == 83 || opcode == 76)) {
            uint32_t source_pc, missing_address;
            if (!vm_conditional_target(runtime, player, opcode, context, cursor, &source_pc,
                                       &missing_address)) {
                VM_STOP(source_pc, missing_address);
            }
            continue;
        }
        if (source_call && opcode == 5) {
            uint32_t source_pc, missing_address;
            if (!vm_held_branch(runtime, player, context, cursor, &source_pc, &missing_address)) {
                VM_STOP(source_pc, missing_address);
            }
            continue;
        }
        if (source_call && (opcode == 7 || opcode == 12)) {
            uint32_t missing_address;
            if (!vm_jump_target(runtime, player, opcode, context, cursor, &missing_address)) {
                VM_STOP(0x88006a20u, missing_address);
            }
            continue; /* 067A8 with the local target; the older guard shortcut is below. */
        }
        if (source_call && opcode == 10) {
            uint32_t source_pc, missing_address;
            if (!vm_cancel_register(runtime, player, context, cursor, &source_pc,
                                    &missing_address)) {
                VM_STOP(source_pc, missing_address);
            }
            continue;
        }
        unsigned operand_x = 0, operand_y = 0;
        if (source_call && opcode == 0) {
            unsigned logical49;
            if (context) {
                VM_READ(logical49, 0x49u, 0x8800669cu);
            } else {
                uint8_t value;
                if (!hooks || !hooks->read_logical49 ||
                    !hooks->read_logical49(hooks->read_logical49_context, &value)) {
                    VM_STOP(0x8800669cu, 0x49u);
                }
                logical49 = value;
            }
            if (logical49 && (uint8_t)runtime->finishing.result_ticks &&
                (uint8_t)runtime->finishing.owner == player + 16) {
                state->timer_q8 = 1792;
                VM_RETURN();
            }
            if ((state->flags & 16) && runtime->commands[player].received_metadata) {
                state->timer_q8 = 0;
                VM_RETURN();
            }
            fighter->recovery_protection = 0; /* 066F4, before idle entry, which is not run here. */
            VM_STOP(0x880066f8u, 0);
        }
        /* Table 33900 maps 27/28/31 directly to the update, and 29/30/32
         * through the flag-40 gate. Skips do not fetch either operand. */
        if (opcode >= 27 && opcode <= 32 &&
            (source_call || (hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions &&
                             runtime->base_rate[0] && runtime->base_rate[1]))) {
            bool pair = opcode >= 31;
            bool current = opcode == 28 || opcode == 30;
            if ((opcode == 29 || opcode == 30 || opcode == 32) && !(state->flags & 0x40)) {
                *cursor += 4;
                continue;
            }
            VM_READ(operand_x, address + 2,
                    pair      ? 0x880073e8u
                    : current ? 0x880073b0u
                              : 0x8800737cu);
            if (pair) {
                /* 073E8..07414 reads both deltas before touching BC, then BD. */
                VM_READ(operand_y, address + 3, 0x880073ecu);
                for (unsigned i = 0; i < 2; ++i) {
                    uint32_t base = runtime->base_rate[i];
                    simulation->fighters[i].motion_rate = (uint16_t)(base + (int8_t)operand_x);
                    simulation->fighters[i].script_rate =
                        (uint16_t)((base >> 16) + (int8_t)operand_y);
                }
            } else {
                /* A failed second read retains the preceding motion halfword. */
                unsigned motion =
                    current ? fighter->motion_rate : (uint16_t)runtime->base_rate[player];
                fighter->motion_rate = (uint16_t)(motion + (int8_t)operand_x);
                VM_READ(operand_y, address + 3, current ? 0x880073bcu : 0x8800738cu);
                unsigned rate = current ? fighter->script_rate : runtime->base_rate[player] >> 16;
                fighter->script_rate = (uint16_t)(rate + (int8_t)operand_y);
            }
            *cursor += 4;
            continue;
        }
        if (source_call && opcode == 20) {
            state->script = 0;
            VM_RETURN();
        }
        if (source_call && (opcode == 1 || opcode == 18)) {
            VM_READ(operand_x, address + 2, opcode == 1 ? 0x8800681cu : 0x88006d20u);
            VM_READ(operand_y, address + 3, opcode == 1 ? 0x88006820u : 0x88006d24u);
            if (operand_x < 0x24u && operand_x + (opcode == 1 ? 2u : 1u) > 0x20u) {
                VM_STOP(opcode == 1 ? 0x8800682cu : 0x88006d30u, 0);
            }
            int group_store = vm_group34_store(runtime, player, opcode, operand_x, operand_y);
            if (group_store < 0) {
                VM_STOP(0x8800682cu, 0x8808bc00u + player * 0x100u + operand_x);
            }
            if (group_store > 0) {
                *cursor += 4u; /* Common067A4 follows the source delay-slot store. */
                continue;
            }
        } else if (source_call && (opcode == 53 || opcode == 54)) {
            if (opcode == 53) {
                KiActorCommands *commands = &runtime->commands[player];
                unsigned target = simulation->fighters[1 - player].character;
                commands->morph_character = ki_character_original(fighter->character);
                commands->morph_palette = commands->body_palette;
                commands->body_palette = runtime->commands[1 - player].body_palette | 128;
                fighter->character = target;
                VM_READ(operand_x, address + 2, 0x88007928u);
                if (operand_x < 1 || operand_x > 12) {
                    VM_STOP(0x88007930u, 0);
                }
                commands->queued_action = morph_enders[target][operand_x - 1];
                *cursor += 4;
                continue;
            }
            VM_READ(operand_x, address + 2, 0x88007940u);
        } else if (source_call && (opcode == 43 || opcode == 47)) {
            VM_READ(operand_x, address + 2, opcode == 43 ? 0x88007610u : 0x88007778u);
            VM_READ(operand_y, address + 3, opcode == 43 ? 0x88007628u : 0x8800777cu);
            if (operand_x >= 0x20u && operand_x < 0x24u) {
                VM_STOP(opcode == 43 ? 0x88007654u : 0x88007784u, 0);
            }
            if (opcode == 43u &&
                vm_group34_store(runtime, 1u - player, opcode, operand_x, operand_y) > 0) {
                *cursor += 4u; /* OppositeSB07654 precedes common067A4. */
                continue;
            }
            if (opcode == 47u && vm_group34_add(runtime, player, operand_x, operand_y) > 0) {
                *cursor += 4u; /* SB0779C precedes common067A4. */
                continue;
            }
        } else if (opcode == 73 || opcode == 75) {
            /* The type store follows the operand read, but the display store
             * precedes it. 07EE4 reads even for a fixed type-five delay. */
            if (opcode == 73) {
                runtime->finishing.display = 1;
            }
            diagnostic->reads_qualified = false; /* Downstream helpers are separate. */
            VM_READ(operand_x, address + 2, opcode == 73 ? 0x88007d9cu : 0x88007ee4u);
        } else if (source_call && (opcode == 17 || opcode == 35 || opcode == 61)) {
            /* Program bytes for the recovered motion commands. Other callers
             * keep their own readers. */
            VM_READ(operand_x, address + 2,
                    opcode == 17   ? 0x88006cbcu
                    : opcode == 35 ? 0x88007450u
                                   : 0x88007ae4u);
            operand_y = 0;
            if (opcode == 17) {
                VM_READ(operand_y, address + 3, 0x88006cbcu);
            }
            diagnostic->reads_qualified = false;
        } else {
            /* The generic handlers, unchanged. Their prefetch and read points
             * have not been checked against the arcade; fixing the cursor here
             * does not make their reads exact. */
            if (source_call) {
                diagnostic->reads_qualified = false;
            }
            operand_x = script_byte(player, address + 2);
            operand_y = script_byte(player, address + 3);
        }
        switch (opcode) {
        case 0: /* 0x880066f8 clears actor state before selecting an idle script. */
            /* 0669c: this revision's byte at logical 0x49 is 17. The result
             * hold comes before the metadata hold; 0x9F18 names the victim as
             * 16 + player. */
            if (runtime->finishing.result_ticks && runtime->finishing.owner == player + 16) {
                state->timer_q8 = 1792;
                VM_RETURN();
            }
            if ((state->flags & 16) && runtime->commands[player].received_metadata) {
                state->timer_q8 = 0;
                VM_RETURN();
            } /* 066e8 loads256 before067e0 subtracts256. */
            fighter->recovery_protection = 0;
            fighter->velocity_x_q8 = 0; /* 06740: idle clears retained +28. */
            state->flags = 0;           /* 06714 clears the whole actor2c byte. */
            finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
            VM_RETURN();
        case 3: {
            /* 06830 advances the free crouch pose, not the 066f8 idle cleanup.
             * It retains accumulated edges (+62) and returns timer101 via067e0.
             * The shared motion code supplies that same crouch clock. */
            KiCancelState retained = runtime->cancels[player];
            finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
            runtime->cancels[player] = retained;
            state->timer_q8 = fighter->motion_timer_q8;
            VM_RETURN();
        }
        case 20:
            finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
            VM_RETURN();
        case 1:
        case 18: /* Actor field writes: group, secondary layer, hurt selector. */
            if (!write_reaction_ticks(runtime, player, opcode, operand_x, operand_y, source_call)) {
                state->error =
                    0x8800682cu; /* Unsupported overlapping SH; no partial neighbor write. */
                VM_RETURN();
            }
            write_command_byte(&runtime->commands[player], operand_x, operand_y);
            if (opcode == 1) {
                write_command_byte(&runtime->commands[player], operand_x + 1, 0);
            }
            /* 0682c/06d30 retain store width. Jago419fa clears only the low
             * byte of +38 before the recovery tick's passive-push walk phase. */
            for (unsigned k = 0; k < (opcode == 1 ? 2u : 1u); ++k) {
                unsigned offset = operand_x + k, value = k ? 0 : operand_y;
                /* A copied fighter can run Riptor's air flame descriptor.
                 * Its SB at +11 preserves the other three velocity bytes. */
                if (offset == 0x11) {
                    fighter->velocity_y_q8 = raw_motion_word(
                        ((uint32_t)fighter->velocity_y_q8 & ~0xff00u) | (value << 8));
                }
                /* 01bf8/01c38 read unsigned Q12 multipliers. Thunder
                 * and Riptor scripts can set just the upper byte. */
                if (offset == 0x59) {
                    fighter->sprite_scale_x = (fighter->sprite_scale_x & 255) | (value << 8);
                }
                if (offset == 0x5b) {
                    fighter->sprite_scale_y = (fighter->sprite_scale_y & 255) | (value << 8);
                }
                if (offset == 0x38) {
                    fighter->walk_phase_q8 = (fighter->walk_phase_q8 & 0xff00) | value;
                }
                if (offset == 0x39) {
                    fighter->walk_phase_q8 = (fighter->walk_phase_q8 & 255) | (value << 8);
                }
                if (offset == 0x3a) {
                    fighter->push_notice = value;
                }
            }
            /* 06858/06884 actor stores also own cancellation halfwords60/62. */
            if (operand_x == 0x60) {
                runtime->cancels[player].mask =
                    opcode == 1 ? operand_y : (runtime->cancels[player].mask & 0xff00) | operand_y;
            }
            if (operand_x == 0x61) {
                runtime->cancels[player].mask =
                    (runtime->cancels[player].mask & 255) | (operand_y << 8);
            }
            if (operand_x == 0x62) {
                runtime->cancels[player].pressed =
                    opcode == 1 ? operand_y
                                : (runtime->cancels[player].pressed & 0xff00) | operand_y;
            }
            if (operand_x == 0x63) {
                runtime->cancels[player].pressed =
                    (runtime->cancels[player].pressed & 255) | (operand_y << 8);
            }
            if (operand_x == 0x50) {
                fighter->action_mask =
                    opcode == 1 ? operand_y : (fighter->action_mask & 0xff00) | operand_y;
            }
            if (operand_x == 0x51) {
                fighter->action_mask = (fighter->action_mask & 255) | (operand_y << 8);
            }
            if (operand_x == 0x52) {
                fighter->command_mask =
                    opcode == 1 ? operand_y : (fighter->command_mask & 0xff00) | operand_y;
            }
            if (operand_x == 0x53) {
                fighter->command_mask = (fighter->command_mask & 255) | (operand_y << 8);
            }
            if (operand_x == 0xa8) {
                state->command_gate = operand_y;
            }
            /* Actor writes also set the +28/+29 velocity. In particular TJ
             * Combo's landing at 47bd8 clears +28 even with flag 4 set. */
            if (operand_x == 0x28) {
                fighter->velocity_x_q8 =
                    (int16_t)(opcode == 1 ? operand_y
                                          : (fighter->velocity_x_q8 & 0xff00) | operand_y);
            }
            if (operand_x == 0x29) {
                fighter->velocity_x_q8 =
                    (int16_t)((fighter->velocity_x_q8 & 255) | (operand_y << 8));
            }
            /* Jago and Thunder can replace +14 before the next
             * frame fetch. A stopped fetch must retain that store. */
            if (operand_x == 0x14 && opcode == 1) {
                state->frame = operand_y;
            }
            if (operand_x == 0x34) {
                /* Checked scripts took this store above. Ordinary fighter
                 * scripts must also retain the high word across SH 0682C. */
                vm_group34_store(runtime, player, opcode, operand_x, operand_y);
            }
            /* 0682C stores a zero-extended byte with SH. Sabrewulf's
             * reaction 42 writes +8C/8D and Jago action 111 writes +8E/8F.
             * The byte form at 06D30 preserves the adjacent counter. */
            if (operand_x == 0x8c) {
                runtime->commands[player].body_palette = operand_y;
            }
            if (operand_x == 0x8e && opcode == 1) {
                runtime->vitals[player].second_bar = 0;
            }
            if (operand_x == 0x94) {
                state->glow = operand_y;
            }
            if (operand_x == 0x8b) {
                state->hurt = operand_y;
            }
            if (operand_x == 0x8a && opcode == 1) {
                state->hurt = 0;
            }
            if (operand_x == 0x2c) {
                state->flags = operand_y;
                fighter->crouching = (operand_y & 1) != 0;
            }
            if (operand_x == 0xa5) {
                fighter->recovery_protection = operand_y;
            }
            if (operand_x == 0xe5) {
                fighter->push_radius_override = (int8_t)operand_y;
            }
            if (operand_x == 0xe4) {
                runtime->vitals[player].danger = operand_y;
            }
            if (operand_x == 0xf8) {
                fighter->jitter_ticks = operand_y;
            }
            if (operand_x == 0x2e) {
                fighter->reaction_landing = (operand_y & 1) != 0;
                fighter->guard_interrupt = (operand_y & 2) != 0;
            }
            if (operand_x == 0x3c) {
                /* 08430 reads signed LH. SB preserves the upper byte. */
                fighter->gravity = opcode == 1
                                       ? (int32_t)operand_y
                                       : raw_motion_half((fighter->gravity & 0xff00) | operand_y);
            }
            if (operand_x == 0x84) {
                fighter->impact_speed_q8 = operand_y;
            }
            if (operand_x == 0x85) {
                fighter->impact_speed_q8 = (fighter->impact_speed_q8 & 255) + (operand_y << 8);
            }
            if (operand_x == 0x86) {
                /* 041E8 reads unsigned decay. The two byte stores
                 * at +86 and +87 need not complete together. */
                fighter->impact_decay_q8 =
                    opcode == 1 ? operand_y : (fighter->impact_decay_q8 & 0xff00) | operand_y;
            }
            if (operand_x == 0x87) {
                fighter->impact_decay_q8 = (fighter->impact_decay_q8 & 255) | (operand_y << 8);
            }
            (*cursor) += 4;
            break;
        case 4: {
            unsigned slot = 0;
            while (slot < 32 && runtime->attacks[slot].life) {
                ++slot;
            }
            if (slot < 32) {
                KiAttack *hit = &runtime->attacks[slot];
                *hit = (KiAttack){
                    .owner = player, .credit = player, .life = operand_x, .type = operand_y};
                runtime->commands[player].attack_slot = slot + 1;
                runtime->commands[player].attack_class = runtime->commands[player].combo;
                state->hit_life = operand_x;
                state->hit_type = operand_y;
                state->hit_connected = 0;
                for (unsigned i = 0; i < 8; i++) {
                    unsigned n = script_byte(player, address + 4 + i);
                    hit->points[i] = (i & 1) ? n + 63 : n;
                    state->hit_xy[i] = (i & 1) ? (int8_t)hit->points[i] - 63 : (int8_t)n;
                }
            }
            (*cursor) += 12;
            break;
        }
        case 5: {
            uint32_t next = (address + 10) & ~3u;
            (*cursor) =
                (runtime->input.held[player] & operand_x) ? script_word(player, next - 4) : next;
            break;
        }
        case 7:
        case 12: {
            if (opcode == 12) {
                runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
            }
            uint32_t target = script_word(player, ((address + 8) & ~3u) - 4);
            if (runtime->guards[player].active &&
                target == crouch_return_scripts[fighter->character]) {
                fighter->motion_group = state->group;
                state->flags = 1;
                finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
                VM_RETURN();
            }
            (*cursor) = target;
            break;
        }
        case 8: { /* 0x88006a24: threat radius, guard kind and notification lifetime. */
            int distance = (simulation->fighters[1 - player].x_q8 - fighter->x_q8) >> 8;
            unsigned radius = operand_x == 255 ? 300 : operand_x;
            if ((unsigned)(distance * distance) <= radius * radius) {
                KiGuardState *g = &runtime->guards[1 - player];
                g->source_air = fighter->shadow_height_q8 != 0; /* 06abc..06acc snapshot. */
                g->source = g->held_source = player + 1;
                g->kind = operand_y & 15;
                g->ticks = ((operand_y & 240) >> 1) + 10;
            }
            (*cursor) += 4;
            break;
        }
        case 9: { /* Hold the preceding pose while back is held and threat persists. */
            KiGuardState *g = &runtime->guards[player];
            (*cursor) += 2;
            if (g->held_source) {
                unsigned actor = g->held_source - 1;
                const KiEffect *source =
                    actor >= 2 && hooks && hooks->effects ? &hooks->effects->actors[actor] : NULL;
                if (source && source->type == 18 && source->kind == 20) {
                    g->selection = 0; /* 06b38–06b88 */
                } else {
                    float sx = actor < 2 ? simulation->fighters[actor].screen_x
                               : source  ? source->sx / 65536.0f
                                         : fighter->screen_x;
                    int away = sx >= fighter->screen_x ? -1 : 1;
                    if (input->direction == away) {
                        (*cursor) -= 4;
                    }
                }
            } else {
                g->selection = 0;
            }
            break;
        }
        case 24:
        case 42:
        case 59: {
            uint32_t next = (address + 8) & ~3u, target = script_word(player, next - 4);
            unsigned mask = opcode == 24 ? 128 : 192;
            if (opcode == 42) {
                runtime->guards[player].block_script = target;
                runtime->guards[player].block_group = (uint8_t)state->group;
            }
            bool taken = opcode == 42 ? (state->flags & mask) == 64 : (state->flags & mask) != 0;
            (*cursor) = taken ? target : next;
            if (taken && opcode == 42) {
                runtime->guards[player].block_script = 0;
                runtime->guards[player].block_group = 0; /* SB0760C in the jump delay slot. */
            }
            break;
        }
        case 10: /* 0x88006b8c: register without clearing accumulated edges. */
            (*cursor) = (address + 10) & ~3u;
            runtime->cancels[player].mask = operand_x | (operand_y << 8);
            runtime->cancels[player].script = script_word(player, (*cursor) - 4);
            break;
        case 53: { /* 078e8: save identity/palette and queue the opponent's original ender. */
            KiActorCommands *commands = &runtime->commands[player];
            unsigned target = simulation->fighters[1 - player].character;
            if (operand_x < 1 || operand_x > 12) {
                state->error = (address & 0xffffff) | (opcode << 24);
                VM_RETURN();
            }
            commands->morph_character = ki_character_original(fighter->character);
            commands->morph_palette = commands->body_palette;
            commands->body_palette = runtime->commands[1 - player].body_palette | 128;
            fighter->character = target;
            commands->queued_action = morph_enders[target][operand_x - 1];
            (*cursor) += 4;
            break;
        }
        case 54:
            if (runtime->commands[player].morph_character) {
                restore_morph(runtime, hooks, simulation, player, operand_x);
                if (source_call) {
                    diagnostic->status = KI_COMBAT_VM_HANDOFF;
                    diagnostic->source_address = 0x88003838u;
                    VM_RETURN();
                }
            } else {
                (*cursor) += 4;
            }
            break;
        case 55: /* 07968: remove the retained actor98 height, then clear it. */
            fighter->elevation_q8 -= fighter->shadow_height_q8;
            fighter->shadow_height_q8 = 0;
            (*cursor) += 2;
            break;
        case 11: /* Original airborne wait loop. */
            if (fighter->shadow_height_q8 <= (int32_t)(operand_y << 8) &&
                fighter->velocity_y_q8 < 0) {
                /* 06bd0..06c5c: Ultra landing starts the CPU boss's sinking variant. */
                if (runtime->announcer.ultra_mode && fighter->character == KI_CHARACTER_EYEDOL &&
                    (runtime->cpu_mask & (1u << player)) && !runtime->boss_death_ticks) {
                    runtime->boss_death_ticks = 1;
                    runtime->boss_death_player = player;
                    runtime->boss_death_kind = 1;
                    fighter->motion_rate = fighter->script_rate = 128;
                    fighter->shadow_hidden = true;
                    fighter->jitter_ticks = 100;
                    if (fighter->velocity_y_q8 < -1536) {
                        fighter->velocity_y_q8 = -1536;
                    }
                    /* 06c58 jumps to 07128 instead of waiting for the usual landing. */
                    finish_actor_combo(runtime, player);
                    (*cursor) -= 2;
                } else {
                    (*cursor) += 4;
                }
            } else {
                (*cursor) -= operand_x;
            }
            break;
        case 33:
            state->glow = operand_x;
            (*cursor) += 4;
            break;
        case 34:
            state->glow = 0;
            (*cursor) += 2;
            break;
        case 35: { /* 07438–074e4: place relative to opponent radius/global axis.
                    * A negative operand also pushes the opponent sixteen units. */
            static const unsigned radius[KI_CHARACTER_COUNT] = {30, 36, 36, 25, 26, 29,
                                                                28, 30, 40, 29, 34};
            int distance = (int8_t)operand_x;
            distance += distance < 0 ? -(int)radius[simulation->fighters[1 - player].character]
                                     : (int)radius[simulation->fighters[1 - player].character];
            int32_t ax = ki_simulation_world_axes(simulation)
                             ? simulation->axis_x
                             : (simulation->prior_gap >= 0 ? 256 : -256);
            int32_t az = ki_simulation_world_axes(simulation) ? simulation->axis_z : 0;
            if (!player) {
                ax = raw_motion_word(0u - (uint32_t)ax);
                az = raw_motion_word(0u - (uint32_t)az);
            }
            KiFighter *other = &simulation->fighters[1 - player];
            fighter->x_q8 =
                raw_motion_word((uint32_t)other->x_q8 + (uint32_t)ax * (uint32_t)distance);
            fighter->depth_q8 =
                raw_motion_word((uint32_t)other->depth_q8 + (uint32_t)az * (uint32_t)distance);
            fighter->velocity_x_q8 = 0;
            if (distance < 0) {
                other->x_q8 = raw_motion_word((uint32_t)other->x_q8 + ((uint32_t)ax << 4));
                other->depth_q8 = raw_motion_word((uint32_t)other->depth_q8 + ((uint32_t)az << 4));
            }
            (*cursor) += 4;
            break;
        }
        case 2:
            if (fighter->shadow_height_q8 < 256) {
                fighter->velocity_y_q8 = (int16_t)(operand_x | (operand_y << 8));
            }
            (*cursor) += 4;
            break;
        case 14:
            fighter->velocity_y_q8 = (int16_t)(operand_x | (operand_y << 8));
            (*cursor) += 4;
            break;
        case 15: {
            /* 06C74 shifts the signed actor halfword, which is relative to facing. */
            uint16_t motion =
                (uint16_t)((uint32_t)fighter->velocity_x_q8 * (uint32_t)fighter->facing);
            fighter->velocity_x_q8 = (raw_motion_half(motion) >> 1) * fighter->facing;
            (*cursor) += 2;
            break;
        }
        case 17: {
            fighter->velocity_x_q8 = (int16_t)(operand_x | (operand_y << 8)) * fighter->facing;
            unsigned mode =
                hooks && hooks->finishing_locks
                    ? (unsigned)hooks->finishing_locks[2] | (unsigned)hooks->finishing_locks[3] << 8
                    : runtime->announcer.ultra_mode;
            uint32_t dot = (uint32_t)simulation->axis_x * (uint32_t)fighter->motion_axis_x +
                           (uint32_t)simulation->axis_z * (uint32_t)fighter->motion_axis_z;
            /* 06cbc..06d1c keeps an opposing retained axis unless 9f12
             * permits the turn. The two MULTs and ADDU wrap at 32 bits.
             * Refresh it when Eyedol starts a headbutt on a projected stage.
             * After a crossover the old axis can send the rush away from
             * the opponent, so its distance branch never reaches the strike. */
            if (mode || raw_motion_word(dot) >= 0 ||
                (!source_call && ki_simulation_world_axes(simulation) &&
                 (address == 0x8807cc40u || address == 0x8807cc8cu || address == 0x8807cd30u))) {
                fighter->motion_axis_x = simulation->axis_x;
                fighter->motion_axis_z = simulation->axis_z;
            }
            (*cursor) += 4;
            break;
        }
        case 19:
            ki_simulation_face_opponent(simulation, player);
            (*cursor) += 2;
            break;
        case 21:
            projectile_spawn(hooks, simulation, player, address);
            (*cursor) += 8;
            break;
        case 23:
            finish_actor_combo(runtime, player);
            (*cursor) += 2;
            break;
        case 47: { /* 07778–0779c: unsigned byte + signed operand, floor0, byte store. */
            if (operand_x != 0xbb) {
                state->error = (address & 0xffffff) | (opcode << 24);
                if (!source_call) {
                    finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
                }
                VM_RETURN();
            }
            int value = (int)runtime->commands[player].charge_count + (int8_t)operand_y;
            runtime->commands[player].charge_count = value < 0 ? 0 : (uint8_t)value;
            (*cursor) += 4;
            break;
        }
        case 61:
        case 62: {
            KiEffectsState *effects = hooks ? hooks->effects : NULL;
            if (effects) {
                for (unsigned i = 2; i < 32; ++i) {
                    KiEffect *e = &effects->actors[i];
                    if (e->type != 18 || e->owner != player ||
                        e->kind != (opcode == 61 ? 20 : 21)) {
                        continue;
                    }
                    if (opcode == 61) {
                        if (abs(fighter->x_q8 - e->saved_x) > 0x3400 ||
                            abs(68608 + fighter->depth_q8 - e->saved_z) > 0x3400) {
                            continue;
                        }
                        e->kind = 21;
                        e->select_ticks = 25;
                        e->select_height = operand_x;
                        e->pc = 0x8806d49e;
                        e->facing = fighter->facing;
                    } else {
                        e->kind = 22;
                        e->speed = 512;
                        e->vy = 0;
                        e->flight_ticks = 0;
                        e->launch_limit = operand_y << 4;
                        e->return_speed = 0; /* 07b88 also clears the upper halfword. */
                        e->x = e->saved_x;
                        e->z = e->saved_z;
                    }
                    break;
                }
            }
            (*cursor) += 4;
            break;
        }
        case 58: { /* 07984–079b0: byte equality branch, aligned inline target. */
            unsigned value;
            if (operand_x == 0xbb) {
                value = runtime->commands[player].charge_count;
            } else if (operand_x == 0x95) {
                value = runtime->commands[player].render_flags;
            } else {
                state->error = (address & 0xffffff) | (opcode << 24);
                if (!source_call) {
                    finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
                }
                VM_RETURN();
            }
            uint32_t next = (address + 10) & ~3u;
            (*cursor) = value == operand_y ? script_word(player, next - 4) : next;
            break;
        }
        case 64: { /* 07bb4: the script picks the blood emitter; its count replaces the bonus. */
            if (!hooks || !hooks->effects || !hooks->effect_bank) {
                state->error = (address & 0xffffff) | (opcode << 24);
                VM_RETURN();
            }
            unsigned slot = 2;
            while (slot < 31 && hooks->effects->actors[slot].type) {
                ++slot;
            }
            uint8_t response[32] = {0};
            response[11] = operand_x;
            response[9] = operand_y;
            ki_effects_spawn_from(hooks->effects, hooks->effect_bank, simulation, 1 - player,
                                  player, 0, response, false, &simulation->fighters[1 - player]);
            hooks->effects->actors[slot].count = script_byte(player, address + 4);
            (*cursor) += 6;
            break;
        }
        case 66: /* 07bd8: breaker result writer, before any contact. */
            runtime->announcer.timer[player] = 160;
            runtime->announcer.count[player] = 99;
            runtime->announcer.bonus[player] = 50000;
            runtime->breaker_notice = 1;
            runtime->vitals[player].score += 50000;
            (*cursor) += 2;
            break;
        case 82:
            runtime->breaker_force = 1;
            (*cursor) += 4;
            break; /* 08060 */
        case 52:
            if (runtime->commands[player].charge_count < 5) {
                ++runtime->commands[player].charge_count;
                if (hooks && hooks->effects) {
                    ki_effects_resource_spawn(hooks->effects, simulation, player,
                                              runtime->commands[player].charge_count);
                }
            }
            (*cursor) += 2;
            break;
        case 41:
            if (runtime->commands[player].morph_character || runtime->announcer.ultra_mode) {
                state->command_gate = 0;
            } else {
                fighter->action_mask = fighter->command_mask = 63;
                state->command_gate = operand_x;
            }
            (*cursor) += 4;
            break;
        case 57: {
            KiFighter *other = &simulation->fighters[1 - player];
            other->action_mask = other->command_mask = operand_x ? 63 : 0;
            unsigned gate = operand_x ? (operand_x | 0x40u) : 0;
            /* 075A8..075CC substitutes the all-strength gate for a nonzero operand. */
            if (operand_x && runtime->easy_combo_breakers) {
                gate = 0x4e;
            }
            runtime->players[1 - player].command_gate = gate;
            (*cursor) += 4;
            break;
        }
        case 38:
            (*cursor) += 4;
            break;
        case 49:
        case 50:
        case 83: {
            uint32_t next = (address + 8) & ~3u;
            KiVitalState *vitals = &runtime->vitals[player];
            if (script_byte(player, address + 1) != 83 && runtime->announcer.ultra_mode) {
                vitals->danger = 1;
            }
            (*cursor) = (!vitals->life_q8 && (vitals->danger || !vitals->second_bar ||
                                              script_byte(player, address + 1) == 83))
                            ? script_word(player, next - 4)
                            : next;
            break;
        }
        case 16:
            if (operand_x && hooks && hooks->order) {
                hooks->order(hooks->context, operand_x >= 10 ? 1 - player : player,
                             operand_x >= 10 ? 1 : operand_x);
            }
            (*cursor) += 4;
            break;
        case 37:
            ki_simulation_shake(simulation, operand_x);
            (*cursor) += 4;
            break;
        case 76: {
            uint32_t next = (address + 8) & ~3u;
            (*cursor) = (!runtime->vitals[player].life_q8 && runtime->vitals[player].second_bar)
                            ? next
                            : script_word(player, next - 4);
            break;
        }
        case 22: {
            KiVitalState *vitals = &runtime->vitals[player];
            fighter->push_radius_override = 0;
            /* CPU Eyedol destruction owns its result; ordinary defeat must not preempt it. */
            if ((runtime->boss_death_ticks && runtime->boss_death_player == player) ||
                (simulation->stage_fall_ticks && simulation->stage_fall_player == player)) {
                (*cursor) -= 2;
                state->timer_q8 = 256;
                VM_RETURN();
            }
            if (!vitals->life_q8) {
                runtime->downed_priority = 0; /* 06E00 */
                vitals->danger_ticks = 0;
                runtime->commands[player].stun = runtime->commands[player].finish = 0;
                runtime->commands[player].invulnerability = 0;
            } /* 06e08/06e0c clears the entire90..93 word. */
            if (!vitals->life_q8) {
                if (!vitals->second_bar) {
                    /* 06e3c..06e54 publishes111 during this actor, before
                     * the other actor's prefix and the later HUD decrement. */
                    if (!hooks || !hooks->match_clock || *hooks->match_clock) {
                        runtime->round_ticks = 111;
                        runtime->round_6229 = 111; /* 06e54, same guard. */
                    }
                    runtime->round_loser = player;
                    vitals->second_bar = 1;
                    vitals->life_q8 = 0x7800;
                    fighter->zero_life = false;
                    vitals->danger_ticks = 0;
                    vitals->chain_hits = 0;
                    runtime->announcer.music_flags &= ~(1u << player);
                } else {
                    if (!(runtime->announcer.music_flags & 8) && !runtime->finishing.result_owner) {
                        KiCombatState *winner = &runtime->players[1 - player];
                        /* 06e74–06ee0: wait for the winner's group to clear, with
                         * a shared 100-attempt limit if the action keeps looping. */
                        if (winner->active && winner->group) {
                            if (++runtime->defeat_retries != 100) {
                                runtime->finish_committed = 20;
                                state->timer_q8 = 0x200;
                                VM_RETURN();
                            }
                            winner->group = 0;
                            winner->frame &= ~0xffu;
                        }
                        /* 06EE0 clears +20 even when it holds an idle script. */
                        if (hooks && hooks->clear_idle) {
                            *hooks->clear_idle |= 1u << (1 - player);
                        }
                        winner->script = 0;
                        winner->active = 0;
                        /* 06EE4..06F20 changes the display and may force danger
                         * before deciding whether this command starts a result. */
                        if (!(uint8_t)runtime->vitals[1 - player].second_bar) {
                            runtime->finishing.display = 3;
                        }
                        const uint8_t *locks = hooks ? hooks->finishing_locks : NULL;
                        bool ultra = locks ? locks[2] || locks[3] : runtime->announcer.ultra_mode;
                        if (ultra) {
                            runtime->finish_committed = 1;
                            vitals->danger = 1;
                        }
                        if (!(uint8_t)vitals->danger) {
                            *cursor += 2; /* 06E6C advances instead of repeating the frame. */
                            continue;
                        }
                        runtime->announcer.music_flags |= 8;
                        if (!ultra && !(runtime->cpu_mask & (1u << (1 - player)))) {
                            /* 06F28–06F48 passes zero for a CPU winner. 06F84
                             * then skips both the cue and the 622B reload. */
                            emit_sound(runtime, hooks, simulation->tick + 1, fighter->character,
                                       player, 5384, true, 0x88006f8c);
                            runtime->announcer.suppression = 80;
                        }
                        emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player,
                                   3, true, 0x88006fa4);
                        /* 06FAC..06FBC publishes the result before the cinematic. */
                        runtime->finishing.result_owner = player + 8;
                        runtime->finishing.result_ticks = 240;
                        if (!cinematic_load(runtime, simulation, 1 - player, 0)) {
                            state->error = 22;
                            VM_RETURN();
                        }
                    }
                    vitals->defeated = 1;
                    state->hit_life = 0;
                    /* 06f54 repeats the preceding frame and its fractional clock,
                     * including ordinary defeat, until the original winner handler. */
                    (*cursor) -= 2;
                    break;
                }
            }
            (*cursor) += 2;
            break;
        }
        case 67:
        case 68: {
            const unsigned target = opcode == 67 ? player : 1 - player;
            if (!cinematic_load(runtime, simulation, target, operand_x)) {
                KI_CRASH_CINEMATIC(simulation, player, fighter, state->action, address, opcode,
                                   target, operand_x, operand_y);
                state->error = opcode;
                VM_RETURN();
            }
            (*cursor) += 4;
            break;
        }
        case 69:
        case 70:
            if (runtime->finishing.cinematic[opcode == 69 ? player : 1 - player].remaining) {
                state->timer_q8 = 256;
                VM_RETURN();
            }
            (*cursor) += 2;
            break;
        case 71:
            runtime->finishing.tint = operand_x;
            runtime->finishing.tint_target = operand_y;
            runtime->finishing.tint_mask =
                script_byte(player, address + 4) | (script_byte(player, address + 5) << 8);
            (*cursor) += 6;
            break;
        case 72: { /* 07cdc–07d8c: global effect VM plus a source-body copy. */
            if (!hooks || !hooks->effects || script_byte(player, address + 5)) {
                state->error = (address & 0xffffff) | (opcode << 24);
                VM_RETURN();
            }
            unsigned owner = player ^ operand_y;
            if (owner >= 2) {
                state->error = (address & 0xffffff) | (opcode << 24);
                VM_RETURN();
            }
            unsigned slot = ki_effects_allocate(hooks->effects);
            KiEffect *e = &hooks->effects->actors[slot];
            const KiFighter *o = &simulation->fighters[owner];
            static const uint8_t palettes[KI_CHARACTER_COUNT] = {7,  32, 44, 1,  49, 19,
                                                                 25, 37, 55, 13, 61};
            e->type = 30;
            e->owner = e->victim = owner;
            e->character = fighter->character;
            e->palette = palettes[fighter->character];
            if (runtime->commands[player].glow_override) {
                e->color = runtime->commands[player].glow_override - 1;
            }
            /* 0700c copies the owner's X, Z and Y, so the copy stays on the
             * owner's depth when a 3D stage's camera turns. */
            e->x = o->x_q8;
            e->z = 68608 + o->depth_q8;
            /* 07d14 keeps the owner Y; 07d74 writes signed impulse+7E. */
            e->y = o->elevation_q8;
            e->impulse = (int8_t)script_byte(player, address + 4);
            e->facing = fighter->facing;
            e->script = operand_x;
            e->variant = script_byte(player, address + 7);
            e->dx = owner ? -256 : 256;
            e->dz = 0;
            (*cursor) += 8;
            break;
        }
        case 73: {
            KiFinishingState *g = &runtime->finishing;
            g->type = operand_x;
            if (hooks && hooks->finishing_locks) {
                hooks->finishing_locks[0] = (uint8_t)operand_x; /* 07da4 SB. */
            }
            if (runtime->commands[player].hits < 3) {
                if (operand_x == 5) {
                    g->display_ticks = 100;
                    if (hooks && hooks->sound) {
                        KiSoundEvent e = {
                            simulation->tick + 1, address, 5520, fighter->character, player, 1, 0};
                        hooks->sound(hooks->sound_context, &e);
                    }
                }
                /* 07DD4 follows the optional 07DC8 sound call. */
                runtime->commands[player].ultra_score_ticks = operand_x == 5 ? 250 : 100;
            }
            runtime->vitals[1 - player].danger_ticks = 200;
            runtime->commands[player].invulnerability = 200;
            runtime->reaction_ticks[1 - player] = 0; /* 07DF4, before shared-clock publication. */
            runtime->announcer.suppression = 0;
            publish_finishing_clock(runtime, simulation,
                                    hooks); /* 07dfc call, after optional5520 sound. */
            g->owner = player ^ 17;
            if (hooks && hooks->finishing_victim) {
                *hooks->finishing_victim = (uint8_t)g->owner; /* 07E14 SB, after 07DFC. */
            }
            (*cursor) += 4;
            break;
        }
        case 75: {
            KiFinishingState *g = &runtime->finishing;
            unsigned type = hooks && hooks->finishing_locks ? hooks->finishing_locks[0] : g->type;
            g->delay = type == 5 ? 250 : (operand_x > 120 ? operand_x - 90 : 30);
            if (!g->result_owner) {
                g->result_owner = player ^ 9;
                g->result_ticks = 230;
                if (!cinematic_load(runtime, simulation, player, 0)) {
                    state->error = opcode;
                    VM_RETURN();
                }
            }
            (*cursor) += 4;
            break;
        }
        case 79: { /* 07f94–07fc4: CPU adds a signed operand, capped at 7800. */
            KiVitalState *vitals = &runtime->vitals[player];
            /* Native play lets Eyedol heal by holding MP in Stomp. Releasing
             * MP leaves the stance available for its ordinary follow-ups. */
            if ((runtime->cpu_mask & (1u << player)) ||
                (!source_call && fighter->character == KI_CHARACTER_EYEDOL && state->action == 14 &&
                 !state->reaction && (runtime->input.held[player] & 2u) && vitals->life_q8 &&
                 !vitals->danger && !vitals->defeated)) {
                int life = (vitals->life_q8 & 0xffff) + (int16_t)(operand_x | (operand_y << 8));
                vitals->life_q8 = (uint16_t)(life < 0x7800 ? life : 0x7800);
            }
            (*cursor) += 4;
            break;
        }
        case 80: {
            unsigned opponent = 1 - player;
            KiFighter *o = &simulation->fighters[opponent];
            if (!cinematic_load(runtime, simulation, opponent, 13)) {
                state->error = opcode;
                VM_RETURN();
            }
            int32_t sx = o->screen_x_q16, sy = o->screen_y_q16;
            runtime->finishing.scene =
                (KiFinishingScene){.phase = 1,
                                   .player = opponent,
                                   .x = sx,
                                   .dx = ((160 * 65536 - sx) / 40) >> 1,
                                   .y = sy,
                                   .dy = (304 * 65536 - sy) / 40,
                                   .dz = 655360,
                                   .base = o->projection_scale ? o->projection_scale : 4096};
            (*cursor) += 4;
            break;
        }
        case 81: { /* 07ff8: launch a copy of the opposite fighter's pose. */
            if (source_call) {
                VM_STOP(0x88007ff8u, 0);
            }
            const unsigned owner = 1 - player;
            KiFighter *source = &simulation->fighters[owner];
            const KiCombatState *pose = &runtime->players[owner];
            if (!hooks || !hooks->effects || pose->group >= 200) {
                state->error = (address & 0xffffff) | (opcode << 24);
                VM_RETURN();
            }
            KiEffect *effect = &hooks->effects->actors[ki_effects_allocate(hooks->effects)];
            const unsigned velocity = operand_x | operand_y << 8;
            *effect = (KiEffect){
                .type = 32,
                .owner = owner,
                .character = source->character,
                .x = source->x_q8,
                .y = source->elevation_q8,
                .z = 68608 + source->depth_q8,
                .vy = (int)velocity - (velocity & 0x8000u ? 0x10000 : 0),
                .group = pose->group,
                .frame = pose->frame,
                .facing = source->facing,
                .palette = runtime->commands[owner].body_palette,
                .kind = runtime->finishing.groups[source->character][pose->group],
                .rate = 0x01000100u,
            };
            source->velocity_y_q8 = -0x400;
            (*cursor) += 4;
            break;
        }
        case 74: { /* 07e80: entry and completion share the opcode. */
            unsigned mode =
                hooks && hooks->finishing_locks
                    ? (unsigned)hooks->finishing_locks[2] | (unsigned)hooks->finishing_locks[3] << 8
                    : runtime->announcer.ultra_mode;
            if (mode == 1) {
                runtime->announcer.ultra_mode = 2;
            } else {
                runtime->commands[player].ultra_score_ticks = 200;
                runtime->announcer.ultra_mode = 1;
                runtime->reaction_ticks[1 - player] =
                    0; /* 07EB0, mode==1 skips this entry clear. */
                runtime->finishing.display = 3; /* 07EC0, delay slot before 07E50. */
                publish_finishing_clock(runtime, simulation,
                                        hooks); /* 07ebc call, before07ecc SH. */
            }
            if (hooks && hooks->finishing_locks) { /* 07ecc SH, after entry effects. */
                hooks->finishing_locks[2] = (uint8_t)runtime->announcer.ultra_mode;
                hooks->finishing_locks[3] = 0;
            }
            (*cursor) += 2;
            break;
        }
        case 77:
            ki_simulation_face_opponent(simulation, player);
            (*cursor) += 4;
            break;
        case 78:
            simulation->body_push_disabled = operand_x;
            (*cursor) += 4;
            break; /* 07f84→A578; both fighters share it. */
        case 6:
            fighter->action_mask = fighter->command_mask = operand_x | (operand_y << 8);
            (*cursor) += 4;
            break;
        case 40:
            fighter->command_mask = operand_x | (operand_y << 8);
            (*cursor) += 4;
            break;
        case 43: /* 07610–07654: opponent DC=1 must preserve an existing DC=3. */
            if (operand_x == 0xa5) {
                simulation->fighters[1 - player].recovery_protection = operand_y;
            } else if (operand_x == 0xf4) {
                runtime->reaction_ticks[1 - player] = (uint8_t)operand_y;
            } else if (operand_x == 0xf8) {
                /* 07654 targets the other fighter. Projection at 01188
                 * decrements the new timer before publishing screen X. */
                simulation->fighters[1 - player].jitter_ticks = operand_y;
            } else if (!(operand_x == 0xdc && operand_y == 1 &&
                         runtime->commands[1 - player].state_dc == 3)) {
                write_command_byte(&runtime->commands[1 - player], operand_x, operand_y);
            }
            (*cursor) += 4;
            break;
        case 44:
        case 48:
        case 63: { /* 07658/0769c/07690: character selector, with side routing. */
            unsigned owner = opcode == 48 ? 1 - player : player,
                     side = opcode == 44 ? player : 1 - player;
            emit_sound(runtime, hooks, simulation->tick + 1, simulation->fighters[owner].character,
                       side, operand_x | (operand_y << 8), false, address);
            (*cursor) += 4;
            break;
        }
        case 51: { /* 077fc–07850, both commands precede suppression70. */
            unsigned command = operand_x | (operand_y << 8);
            emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player,
                       command == 65 ? command : command + 4000, true, address);
            emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player,
                       command == 65 ? command : command + player * 2000, true, address);
            runtime->announcer.suppression = 70;
            (*cursor) += 4;
            break;
        }
        case 45:
        case 56: /* 076e4/07700: direct command; only 56 adds side*2000. */
            emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player,
                       (operand_x | (operand_y << 8)) + (opcode == 56 ? player * 2000 : 0), true,
                       address);
            (*cursor) += 4;
            break;
        case 39:
        case 60: /* Reached only without hint hooks; see above. */
            /* Adaptive-opponent and combo bookkeeping not yet recovered. In
             * the arcade, opcode 60 also draws from the RNG, which this path
             * does not do. */
            if (source_call) {
                state->error = (address & 0xffffff) | (opcode << 24);
                VM_RETURN(); /* The raw interpreter stops instead of skipping it. */
            }
            (*cursor) += 4;
            break;
        default:
            state->error = (address & 0xffffff) | (opcode << 24);
            if (!source_call) {
                finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
            }
            VM_RETURN();
        }
    }
    state->error = 0xffffffff;
    if (!source_call) {
        finish_action(runtime, hooks, simulation, fighter, state, player, input->down);
    }
    (void)input;
    VM_RETURN();
}

#undef VM_READ
#undef VM_STOP
#undef VM_RETURN

static void advance_fighter_script_run(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                       KiSimulation *simulation, unsigned player,
                                       const KiInput *input, bool source_call,
                                       const KiCombatVmReadContext *context,
                                       KiCombatVmResult *diagnostic) {
    advance_fighter_script_from(runtime, hooks, simulation, player, input,
                                source_call ? VM_SOURCE : VM_NATIVE, context, diagnostic);
}

static void advance_fighter_script_entry(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                         KiSimulation *simulation, unsigned player,
                                         const KiInput *input, bool source_call) {
    advance_fighter_script_run(runtime, hooks, simulation, player, input, source_call, NULL, NULL);
}

static void advance_fighter_script(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                   KiSimulation *simulation, unsigned player,
                                   const KiInput *input) {
    advance_fighter_script_entry(runtime, hooks, simulation, player, input, false);
}
