/* The effect pool and particles declared in effects.h: spawning, the effect
 * script interpreter, physics, projection, character-specific effects and
 * the checked blood emitter routines. */

#include "core/effects/effects.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <string.h>
#include <math.h>

static unsigned effect_le16(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

static bool rooftop_effects(const KiSimulation *s) {
    return s->stage >= KI1_STAGE_CASTLE_ROOFTOP && s->stage <= KI1_STAGE_SKY_PLATFORM;
}

void ki_effects_begin_tick(KiEffectsState *ctx, const KiSimulation *s) {
    for (unsigned p = 0; p < 2; ++p) {
        ctx->previous_fighter_x[p] = rooftop_effects(s)
                                         ? s->fighters[p].screen_x_q16
                                         : (int32_t)lrintf(s->fighters[p].screen_x * 65536.0f);
    }
}

static unsigned le32(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static unsigned
random_byte(KiEffectsState *ctx) { /* Arcade XOR/rotate, deterministic virtual Count. */
    ctx->random_clock += 0x9e3779b9u;
    ctx->rng ^= (ctx->rng >> 9) ^ (ctx->rng << 23) ^ ctx->random_clock;
    return ctx->rng & 255;
}

void ki_effects_order(KiEffectsState *ctx, unsigned actor, unsigned pos) {
    if (actor >= 32 || pos < 1 || pos > 32) {
        ++ctx->errors;
        return;
    }
    unsigned old = 0;
    while (old < 32 && ctx->order[old] != actor) {
        ++old;
    }
    if (old == 32) {
        ++ctx->errors;
        return;
    }
    memmove(ctx->order + old, ctx->order + old + 1, 31 - old);
    memmove(ctx->order + pos, ctx->order + pos - 1, 32 - pos);
    ctx->order[pos - 1] = actor;
}

void ki_effects_reset(KiEffectsState *ctx) {
    memset(ctx, 0, sizeof(*ctx));
    for (unsigned i = 0; i < 32; ++i) {
        ctx->order[i] = i;
    }
    ctx->rng = 0x31415926;
    ctx->random_clock = 0;
    ctx->active = ctx->peak = ctx->errors = 0;
}

unsigned ki_effects_allocate(KiEffectsState *ctx) {
    unsigned i = 2;
    while (i < 31 && ctx->actors[i].type) {
        ++i;
    }
    memset(&ctx->actors[i], 0, sizeof(KiEffect));
    return i;
}

KiEffectEmitterResult ki_effects_emitter_checked(KiEffectsState *ctx, const KiSimulation *s,
                                                 unsigned actor, KiCpuAiRandomChecked random,
                                                 void *context) {
    KiEffectEmitterResult result = {0};
    result.status = KI_EFFECT_EMITTER_BAD_CONTEXT;
    if (!ctx || !s || actor < 2 || actor >= 32 || ctx->actors[actor].type != 16) {
        return result;
    }
    KiEffect *e = &ctx->actors[actor];
    static const uint32_t callers[] = {0x8800420cu, 0x88004228u, 0x88004244u};
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t word;
        if (!ki_cpu_ai_random_request(NULL, random, context, &word)) {
            result.status = KI_EFFECT_EMITTER_MISSING_RANDOM;
            result.source_address = 0x88005bf0u;
            result.random_caller = callers[i];
            return result;
        }
        result.random_words[i] = word;
        ++result.draws_completed;
        if (i == 0) {
            result.vertical_spread_t4 = ((word & 255u) * e->spread_y) >> 4;
        } else if (i == 1) {
            result.speed_spread_t5 = ((word & 255u) * e->spread_speed) >> 4;
        } else {
            uint32_t minimum = e->angle_min, range = (uint32_t)e->angle_max - minimum;
            result.angle_t1 = minimum;
            if (range) {
                result.angle_t1 += (range * (word & 255u)) >> 8; /* Low32, then logical SRL. */
            }
        }
    }
    result.victim_slot = e->victim;
    if (e->victim > 255u) {
        result.status = KI_EFFECT_EMITTER_MISSING_VICTIM;
        result.source_address = 0x88004274u;
        return result;
    }
    if (e->victim >= 2 || s->fighters[e->victim].character >= KI_CHARACTER_COUNT) {
        result.status = KI_EFFECT_EMITTER_MISSING_VICTIM;
        result.source_address = 0x88004288u;
        return result;
    }
    if (ki_character_original(s->fighters[e->victim].character) == 3) {
        memset(e, 0, sizeof(*e));
        result.status = KI_EFFECT_EMITTER_CANCELLED;
        return result;
    }
    result.status = KI_EFFECT_EMITTER_STOPPED_EMISSION;
    result.source_address = 0x88004298u;
    return result;
}

static int32_t emitter_signed32(uint32_t bits) {
    int32_t value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static int16_t emitter_signed16(uint32_t bits) {
    uint16_t half = (uint16_t)bits;
    int16_t value;
    memcpy(&value, &half, sizeof value);
    return value;
}

static uint32_t emitter_sra8(uint32_t bits) {
    return (bits >> 8) | (bits & 0x80000000u ? 0xff000000u : 0);
}

static KiEffectEmitterBirthResult emitter_birth_stop(KiEffectEmitterBirthResult result,
                                                     KiEffectEmitterBirthStatus status, uint32_t pc,
                                                     uint32_t address) {
    result.status = status;
    result.source_address = pc;
    result.read_address = address;
    return result;
}

KiEffectEmitterBirthResult
ki_effects_emitter_birth_checked(KiEffectsState *ctx, const uint8_t *bank, const KiSimulation *s,
                                 unsigned actor, KiCpuAiRandomChecked random, void *random_context,
                                 const KiEffectEmitterBorrow *borrow) {
    KiEffectEmitterBirthResult result = {0};
    result.status = KI_EFFECT_BIRTH_BAD_CONTEXT;
    result.prefix.status = KI_EFFECT_EMITTER_BAD_CONTEXT;
    if (!ctx || !bank || !s || !borrow || actor < 2 || actor >= 32 ||
        ctx->actors[actor].type != 16) {
        return result;
    }
    result.prefix = ki_effects_emitter_checked(ctx, s, actor, random, random_context);
    if (result.prefix.status == KI_EFFECT_EMITTER_CANCELLED) {
        result.status = KI_EFFECT_BIRTH_CANCELLED;
        result.parent_cleared = true;
        return result;
    }
    if (result.prefix.status != KI_EFFECT_EMITTER_STOPPED_EMISSION) {
        result.status = KI_EFFECT_BIRTH_PREFIX_STOPPED;
        result.source_address = result.prefix.source_address;
        return result;
    }
    unsigned child = 2;
    while (child < 31) {
        unsigned type = ctx->actors[child].type;
        if (type > 255) {
            return emitter_birth_stop(result, KI_EFFECT_BIRTH_UNREPRESENTABLE_BYTE, 0x88005400u,
                                      0x8808bc00u + child * 256);
        }
        if (!type) {
            break;
        }
        ++child;
    }
    memset(&ctx->actors[child], 0, sizeof(KiEffect));
    result.child_allocated = true;
    result.child_slot = child;
    KiEffect *e = &ctx->actors[actor], *p = &ctx->actors[child];
    bool alias = child == actor;
    unsigned victim = result.prefix.victim_slot;
    const KiEffectEmitterVictimRaw *f = &borrow->victim[victim];
    uint32_t parent_address = 0x8808bc00u + actor * 256,
             victim_address = 0x8808bc00u + victim * 256;
    p->type = 17;
    p->stretch_x = p->stretch_y = 4096;
    if (e->palette > 255) {
        return emitter_birth_stop(result, KI_EFFECT_BIRTH_UNREPRESENTABLE_BYTE, 0x880042b4u,
                                  parent_address + 0x8c);
    }
    p->palette = e->palette;
    uint32_t angle = result.prefix.angle_t1;
    if (f->facing < 0) {
        angle = 0 - angle;
    }
    angle &= 255;
    int co = bank[KI_FX_COSINES + (angle & 63)], sn = bank[KI_FX_COSINES + ((angle & 63) ^ 63)];
    if (angle >= 192) {
        int old = co;
        co = sn;
        sn = -old;
    } else if (angle >= 128) {
        co = -co;
        sn = -sn;
    } else if (angle >= 64) {
        int old = co;
        co = -sn;
        sn = old;
    }
    uint32_t dx = (uint32_t)(int32_t)e->dx, dz = (uint32_t)(int32_t)e->dz;
    uint32_t rotated_x = dx * (uint32_t)co + dz * (uint32_t)sn;
    uint32_t rotated_z = dz * (uint32_t)co - dx * (uint32_t)sn;
    p->dx = emitter_signed16(emitter_sra8(rotated_x));
    p->dz = emitter_signed16(emitter_sra8(rotated_z));
    p->decay = e->decay;
    p->speed = emitter_signed16((uint32_t)(int32_t)e->speed + result.prefix.speed_spread_t5);
    if (e->victim > 255) {
        return emitter_birth_stop(result, KI_EFFECT_BIRTH_UNREPRESENTABLE_BYTE, 0x88004300u,
                                  parent_address + 0x39);
    }
    uint32_t offset =
        alias ? (uint32_t)(int32_t)(int8_t)(uint8_t)p->x : (uint32_t)(int32_t)e->offset_x;
    if (e->victim) {
        offset = 0 - offset;
    }
    p->x = emitter_signed32(f->x + borrow->world_axis_x * offset);
    p->z = emitter_signed32(f->z + borrow->world_axis_z * offset);
    uint32_t height = alias ? ((uint32_t)p->z & 255u) : e->offset_y;
    if (height >= 208) {
        height = 0 - (height ^ 255u);
    }
    p->y = emitter_signed32(f->y + (height << 8));
    uint32_t velocity = (uint32_t)e->vy;
    p->vy = emitter_signed32(velocity ? (velocity + result.prefix.vertical_spread_t4) : 0);
    p->gravity = velocity ? 80 : 0;
    p->victim = victim;
    uint32_t scale;
    if (!borrow->read_retained_scale ||
        !borrow->read_retained_scale(borrow->context, victim, &scale)) {
        return emitter_birth_stop(result, KI_EFFECT_BIRTH_MISSING_RETAINED70, 0x8800438cu,
                                  victim_address + 0x70);
    }
    p->word_5c = scale;
    if (e->script > 255) {
        return emitter_birth_stop(result, KI_EFFECT_BIRTH_UNREPRESENTABLE_BYTE, 0x8800439cu,
                                  parent_address + 0x20);
    }
    unsigned initializer = e->script;
    /* The 38 definitions use these eleven initializer programs; only these
     * are supported. Only here is the +1C group equal to +34 and the rate fixed; kind is
     * +61, never part of +34. */
    const uint32_t admitted = (1u << 0) | (1u << 1) | (1u << 2) | (1u << 8) | (1u << 17) |
                              (1u << 18) | (1u << 19) | (1u << 20) | (1u << 21) | (1u << 22) |
                              (1u << 25);
    if (initializer >= 32 || !(admitted & (1u << initializer))) {
        return emitter_birth_stop(result, KI_EFFECT_BIRTH_UNSUPPORTED_INITIALIZER, 0x880063bcu,
                                  0x8805e317u + initializer * 8);
    }
    const uint8_t *d = bank + KI_FX_SCRIPTS + initializer * 8;
    p->attack_class = d[7];
    p->pc = le32(d) - 0x8805e310u;
    p->group = d[4];
    uint8_t flags = d[6]; /* 063D8 load; SH2C is the063E8 return delay store. */
    p->timer = 0;
    p->frame = 0;
    p->flags = flags;
    p->script = initializer;
    p->rate = 0x01000100u; /* 043A8 SW to +40; +4C is not modelled. */
    p->sy = 0;             /* 043B4 delay store, after current40 publication. */
    if (alias) {
        result.status = KI_EFFECT_BIRTH_BORN;
        return result;
    }
    uint8_t mode;
    if (!borrow->read_dc20 || !borrow->read_dc20(borrow->context, &mode)) {
        return emitter_birth_stop(result, KI_EFFECT_BIRTH_MISSING_DC20, 0x880043bcu, 0x8808dc20u);
    }
    if (e->count > 255) {
        return emitter_birth_stop(result, KI_EFFECT_BIRTH_UNREPRESENTABLE_BYTE, 0x880043c4u,
                                  parent_address + 0x38);
    }
    uint32_t count = e->count, cap = mode == 2 ? 7 : 3;
    if (mode != 3 && count > cap) {
        count = cap;
    }
    --count;
    e->count = count & 255u;
    if (!count) {
        memset(e, 0, sizeof *e);
        result.parent_cleared = true;
    }
    result.status = KI_EFFECT_BIRTH_BORN;
    return result;
}

static KiEffectEmitterConstructResult emitter_construct_stop(KiEffectEmitterConstructResult r,
                                                             KiEffectEmitterConstructStatus status,
                                                             uint32_t pc, uint32_t address) {
    r.status = status;
    r.source_address = pc;
    r.read_address = address;
    return r;
}

/* Reads 1, 2 or 4 bytes of effect data at an arcade address. A multi-byte
 * read succeeds only if every byte is in the data. There is no RAM fallback
 * and no limit on definition or anatomy counts. */
static bool emitter_source_read(const uint8_t *bank, uint32_t address, unsigned width,
                                uint32_t *out) {
    uint32_t value = 0;
    for (unsigned i = 0; i < width; ++i) {
        bool found = false;
        for (unsigned j = 0; j < sizeof ki_effect_source_spans / sizeof ki_effect_source_spans[0];
             ++j) {
            const KiEffectSourceSpan *span = &ki_effect_source_spans[j];
            uint32_t delta = address + i - span->source;
            if (delta < span->bytes) {
                value |= (uint32_t)bank[span->offset + delta] << (i * 8);
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    *out = value;
    return true;
}

KiEffectEmitterConstructResult
ki_effects_emitter_construct_checked(KiEffectsState *ctx, const uint8_t *bank,
                                     const KiSimulation *s, unsigned player, uint8_t definition,
                                     uint8_t anatomy, const KiEffectEmitterConstructBorrow *b) {
    KiEffectEmitterConstructResult r = {0};
    r.status = KI_EFFECT_CONSTRUCT_BAD_CONTEXT;
    if (!ctx || !bank || !s || !b || player >= 2) {
        return r;
    }
    unsigned child = 2;
    while (child < 31) {
        unsigned type = ctx->actors[child].type;
        if (type > 255) {
            return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNREPRESENTABLE_BYTE, 0x88005400u,
                                          0x8808bc00u + child * 256);
        }
        if (!type) {
            break;
        }
        ++child;
    }
    memset(&ctx->actors[child], 0, sizeof(KiEffect));
    r.child_allocated = true;
    r.child_slot = child;
    KiEffect *e = &ctx->actors[child];
    uint32_t record = 0x8803422au + definition * 10u, value;
    uint32_t axis_x = b->world_axis_x, axis_z = b->world_axis_z;
    if (player) {
        axis_x = 0 - axis_x;
        axis_z = 0 - axis_z;
    }
    if (!emitter_source_read(bank, record, 2, &value)) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNSUPPORTED_DEFINITION, 0x8800a3e4u,
                                      record);
    }
    e->speed = emitter_signed16(value);
    e->dx = emitter_signed16(axis_x);
    e->dz = emitter_signed16(axis_z);
    unsigned character = s->fighters[player].character;
    uint32_t fighter = 0x8808bc00u + player * 256u;
    if (character >= KI_CHARACTER_COUNT) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNBOUND_CHARACTER, 0x8800a400u,
                                      fighter);
    }
    unsigned original = ki_character_original(character);
    uint32_t address = ki_effect_anatomy_sources[original] + anatomy * 3u;
    if (!emitter_source_read(bank, address, 1, &value)) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNSUPPORTED_ANATOMY, 0x8800a420u,
                                      address);
    }
    uint8_t offset = (uint8_t)value;
    memcpy(&e->offset_x, &offset, 1);
    if (!emitter_source_read(bank, address + 1u, 1, &value)) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNSUPPORTED_ANATOMY, 0x8800a428u,
                                      address + 1u);
    }
    e->offset_y = (uint8_t)value;
    /* A430 re-reads the same immutable selected identity before reached8C. */
    original = ki_character_original(s->fighters[player].character);
    uint8_t palette;
    if (!b->read_body_palette || !b->read_body_palette(b->context, player, &palette)) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_MISSING_PALETTE, 0x8800a434u,
                                      fighter + 0x8c);
    }
    if (original != 5 && original != 7) {
        if (!emitter_source_read(bank, address + 2u, 1, &value)) {
            return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNSUPPORTED_ANATOMY, 0x8800a448u,
                                          address + 2u);
        }
        palette = (uint8_t)value;
        if (palette == 68) {
            uint8_t gate;
            if (!b->read_dc21 || !b->read_dc21(b->context, &gate)) {
                return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_MISSING_DC21, 0x8800a45cu,
                                              0x8808dc21u);
            }
            if (gate) {
                palette = 255;
            }
        }
    }
    e->palette = palette;
    e->decay = 8;
    if (!emitter_source_read(bank, record + 2u, 2, &value)) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNSUPPORTED_DEFINITION, 0x8800a478u,
                                      record + 2u);
    }
    e->vy = (int32_t)emitter_signed16(value);
    if (!emitter_source_read(bank, record + 4u, 1, &value)) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNSUPPORTED_DEFINITION, 0x8800a488u,
                                      record + 4u);
    }
    e->script = value;
    if (!emitter_source_read(bank, record + 6u, 2, &value)) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNSUPPORTED_DEFINITION, 0x8800a494u,
                                      record + 6u);
    }
    e->spread_speed = (uint8_t)value;
    e->spread_y = (uint8_t)(value >> 8);
    if (!emitter_source_read(bank, record + 8u, 2, &value)) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNSUPPORTED_DEFINITION, 0x8800a49cu,
                                      record + 8u);
    }
    e->angle_min = (uint8_t)value;
    e->angle_max = (uint8_t)(value >> 8);
    e->type = 16;
    uint8_t mode;
    if (!b->read_dc20 || !b->read_dc20(b->context, &mode)) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_MISSING_DC20, 0x8800a4acu,
                                      0x8808dc20u);
    }
    unsigned bonus = 0;
    if (mode == 3) {
        uint8_t chain;
        if (!b->read_chain || !b->read_chain(b->context, &chain)) {
            return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_MISSING_CHAIN, 0x8800a4bcu,
                                          0x88087b7eu);
        }
        uint32_t bonus_address = 0x880343a6u + (chain < 16 ? chain : 15);
        if (!emitter_source_read(bank, bonus_address, 1, &value)) {
            return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNSUPPORTED_DEFINITION,
                                          0x8800a4dcu, bonus_address);
        }
        bonus = value;
    }
    if (!emitter_source_read(bank, record + 5u, 1, &value)) {
        return emitter_construct_stop(r, KI_EFFECT_CONSTRUCT_UNSUPPORTED_DEFINITION, 0x8800a4e0u,
                                      record + 5u);
    }
    unsigned count = value + bonus;
    if (mode != 3 && count >= 3) {
        count = 2;
    }
    e->count = count & 255u;
    e->victim = player;
    r.status = KI_EFFECT_CONSTRUCTED;
    return r;
}

static KiEffectEmitterOpcode64Result emitter_opcode64_stop(KiEffectEmitterOpcode64Result r,
                                                           KiEffectEmitterOpcode64Status status,
                                                           uint32_t pc, uint32_t address) {
    r.status = status;
    r.source_address = pc;
    r.read_address = address;
    return r;
}

KiEffectEmitterOpcode64Result
ki_effects_emitter_opcode64_checked(KiEffectsState *ctx, const uint8_t *bank, const KiSimulation *s,
                                    unsigned player, uint32_t script,
                                    const KiEffectEmitterOpcode64Borrow *b) {
    KiEffectEmitterOpcode64Result r = {0};
    r.status = KI_EFFECT_OPCODE64_BAD_CONTEXT;
    r.constructor.status = KI_EFFECT_CONSTRUCT_BAD_CONTEXT;
    if (!ctx || !bank || !s || !b || !b->constructor || player >= 2) {
        return r;
    }
    if (!b->write_chain || !b->write_chain(b->chain_context, 0)) {
        return emitter_opcode64_stop(r, KI_EFFECT_OPCODE64_MISSING_CHAIN_STORE, 0x88007bb8u,
                                     0x88087b7eu);
    }
    uint8_t definition, anatomy, count;
    if (!b->read_script_byte || !b->read_script_byte(b->script_context, script + 2u, &definition)) {
        return emitter_opcode64_stop(r, KI_EFFECT_OPCODE64_MISSING_SCRIPT_BYTE, 0x88007bbcu,
                                     script + 2u);
    }
    if (!b->read_script_byte(b->script_context, script + 3u, &anatomy)) {
        return emitter_opcode64_stop(r, KI_EFFECT_OPCODE64_MISSING_SCRIPT_BYTE, 0x88007bc4u,
                                     script + 3u);
    }
    r.constructor = ki_effects_emitter_construct_checked(ctx, bank, s, player, definition, anatomy,
                                                         b->constructor);
    if (r.constructor.status != KI_EFFECT_CONSTRUCTED) {
        return emitter_opcode64_stop(r, KI_EFFECT_OPCODE64_CONSTRUCTOR_STOPPED,
                                     r.constructor.source_address, r.constructor.read_address);
    }
    if (!b->read_script_byte(b->script_context, script + 4u, &count)) {
        return emitter_opcode64_stop(r, KI_EFFECT_OPCODE64_MISSING_SCRIPT_BYTE, 0x88007bc8u,
                                     script + 4u);
    }
    r.next_script = script + 6u;
    ctx->actors[r.constructor.child_slot].count = count;
    r.status = KI_EFFECT_OPCODE64_COMPLETE;
    r.resume_source_address = 0x880067a8u;
    return r;
}

static KiEffectBloodPhaseResult blood_phase_stop(KiEffectBloodPhaseStatus status, uint32_t pc,
                                                 uint32_t address) {
    KiEffectBloodPhaseResult r = {status, pc, address};
    return r;
}

static KiEffectBloodPhaseResult blood_phase_delete(KiEffect *e) {
    memset(e, 0, sizeof(*e));
    return blood_phase_stop(KI_EFFECT_BLOOD_DELETED, 0, 0);
}

KiEffectBloodPhaseResult ki_effects_blood_phase_checked(KiEffectsState *ctx, unsigned actor,
                                                        const KiEffectBloodPhaseBorrow *b) {
    if (!ctx || !b || actor < 2 || actor >= 32 || ctx->actors[actor].type != 17) {
        return blood_phase_stop(KI_EFFECT_BLOOD_BAD_CONTEXT, 0, 0);
    }
    KiEffect *e = &ctx->actors[actor];
    uint32_t address = 0x8808bc00u + actor * 256u;
    uint32_t first, second;
    uint8_t byte, mode;
    uint16_t half;
    if (e->scale) {
        if (!b->read_fighter_scale || !b->read_fighter_scale(b->context, 0, &first)) {
            return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x88004448u, 0x8808bc70u);
        }
        if (!b->read_fighter_scale(b->context, 1, &second)) {
            return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x8800444cu, 0x8808bd70u);
        }
        uint32_t average = (first + second) >> 1;
        if ((first + second) & 0x80000000u) {
            average |= 0x80000000u;
        }
        uint32_t extra = (average >> 4) | (average & 0x80000000u ? 0xf0000000u : 0);
        uint32_t threshold = average + extra;
        unsigned position = emitter_signed32((uint32_t)e->scale - threshold) >= 0 ? 1u : 28u;
        uint32_t seen = 0;
        for (unsigned i = 0; i < 32; ++i) {
            unsigned slot = ctx->order[i];
            if (slot >= 32 || (seen & (1u << slot))) {
                return blood_phase_stop(KI_EFFECT_BLOOD_UNSUPPORTED_ORDER, 0x88006314u,
                                        0x880872a0u);
            }
            seen |= 1u << slot;
        }
        ki_effects_order(ctx, actor, position);
    }
    if (!b->read_dc20 || !b->read_dc20(b->context, &mode)) {
        return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x8800447cu, 0x8808dc20u);
    }
    if (!mode) {
        return blood_phase_delete(e);
    }
    if (mode != 3) {
        uint32_t amount = 0x00500050u;
        bool subtract = true;
        if (mode == 2) {
            if (!b->read_finishing_type || !b->read_finishing_type(b->context, &byte)) {
                return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x880044a8u, 0x88089f10u);
            }
            amount = byte ? 0x01000100u : 0x02000200u;
            if (e->shadow_height) {
                subtract = false;
            }
        }
        if (subtract) {
            uint32_t packed = (uint32_t)e->stretch_x | ((uint32_t)e->stretch_y << 16);
            packed -= amount;
            if (emitter_signed32(packed) <= 0) {
                return blood_phase_delete(e);
            }
            e->stretch_x = (uint16_t)packed;
            e->stretch_y = (uint16_t)(packed >> 16);
        }
    }
    if (e->victim >= 2) {
        return blood_phase_stop(KI_EFFECT_BLOOD_UNSUPPORTED_VICTIM, 0x880044e4u, address + 0x38u);
    }
    if (!b->read_victim_x || !b->read_victim_x(b->context, e->victim, &first)) {
        return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x880044f0u,
                                0x8808bc68u + e->victim * 256u);
    }
    e->facing = emitter_signed32((uint32_t)e->sx - first) >= 0 ? 2 : -2;
    if (emitter_signed16((uint32_t)e->sy >> 16) >= 291) {
        return blood_phase_delete(e);
    }
    if (!b->read_actor_rate_low || !b->read_actor_rate_low(b->context, actor, &half)) {
        return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x8800842cu, address + 0x40u);
    }
    int32_t rate = emitter_signed16(half), gravity = emitter_signed16((uint32_t)e->gravity);
    uint32_t work = ((uint32_t)e->vy << 8) - (uint32_t)(gravity * rate);
    uint32_t velocity = emitter_sra8(work), displacement = emitter_sra8(work * (uint32_t)rate);
    e->vy = emitter_signed32(velocity);
    e->y = emitter_signed32(emitter_sra8(((uint32_t)e->y << 8) + displacement));
    bool forced = false;
    if (e->vy >= 0) {
        if (!b->read_finishing_type || !b->read_finishing_type(b->context, &byte)) {
            return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x88004530u, 0x88089f10u);
        }
        forced = byte != 0;
    }
    if (!forced) {
        if (!b->read_stage || !b->read_stage(b->context, &byte)) {
            return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x8800454cu, 0x88086238u);
        }
        forced = byte == 5;
    }
    if (forced) {
        e->shadow_height = 0x2000;
    } else {
        uint32_t floor = 0;
        if (!b->read_boss_death_kind || !b->read_boss_death_kind(b->context, &byte)) {
            return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x880085f8u, 0x88089f2fu);
        }
        uint32_t x = (uint32_t)e->x;
        bool override = false;
        if (byte) {
            if (!b->read_boss_death_player || !b->read_boss_death_player(b->context, &byte)) {
                return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x8800860cu, 0x88089f2eu);
            }
            override = byte == actor;
        }
        if (override) {
            if (!b->read_boss_death_ticks || !b->read_boss_death_ticks(b->context, &half)) {
                return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x880085dcu, 0x88089f2cu);
            }
            floor = (uint32_t)e->y - ((uint32_t)half << 10);
        } else {
            if (!b->read_stage(b->context, &byte)) {
                return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_READ, 0x88008620u, 0x88086238u);
            }
            if (byte == 6 || byte == 5) {
                return blood_phase_stop(KI_EFFECT_BLOOD_UNSUPPORTED_FLOOR,
                                        byte == 6 ? 0x88008550u : 0x88008680u, 0);
            }
            if (byte == 1) {
                uint32_t delta = 0xffff9a00u - x;
                if (emitter_signed32(delta) >= 0) {
                    delta += 0xc00u;
                    if (emitter_signed32(delta) >= 0x3800) {
                        delta += 0xc00u;
                    }
                    floor = delta / 3u;
                }
            }
        }
        uint32_t height = (uint32_t)e->y - floor;
        if (emitter_signed32(height) <= 0) {
            e->y = emitter_signed32(floor);
            e->vy = -1536;
            height = 0;
        }
        e->shadow_height = emitter_signed32(height);
    }
    uint32_t movement = (uint16_t)e->impulse;
    if (!movement) {
        movement = (uint16_t)e->speed;
    }
    if (movement) {
        int32_t dx = e->dx;
        e->impulse = 0;
        uint32_t delta = emitter_sra8(movement * (uint32_t)dx);
        if (!b->write_delta_x || !b->write_delta_x(b->context, delta)) {
            return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_SCRATCH_WRITE, 0x880041bcu,
                                    0x88087b20u);
        }
        e->x = emitter_signed32((uint32_t)e->x + delta);
        delta = emitter_sra8(movement * (uint32_t)(int32_t)e->dz);
        if (!b->write_delta_z || !b->write_delta_z(b->context, delta)) {
            return blood_phase_stop(KI_EFFECT_BLOOD_MISSING_SCRATCH_WRITE, 0x880041dcu,
                                    0x88087b24u);
        }
        e->z = emitter_signed32((uint32_t)e->z + delta);
        uint32_t decay = e->decay, speed = (uint16_t)e->speed;
        e->speed = emitter_signed16(speed > decay ? speed - decay : 0);
    }
    return blood_phase_stop(KI_EFFECT_BLOOD_STOPPED_VM, 0x88004574u, 0);
}

static KiEffectBloodVmResult blood_vm_stop(KiEffectBloodVmResult r, KiEffectBloodVmStop stop,
                                           uint32_t pc, uint32_t address) {
    r.status = KI_EFFECT_BLOOD_VM_STOPPED;
    r.stop = stop;
    r.source_address = pc;
    r.access_address = address;
    return r;
}

/* The script entered at 04574 plus the tail at 0457C. When the script clears
 * +20, the actor is deleted at once, before any callback can see it. A pc of
 * 0 is a valid script position, not a halt. */
static KiEffectBloodVmResult blood_vm_tail_checked(KiEffectsState *ctx, unsigned actor,
                                                   const KiEffectBloodVmBorrow *b) {
    KiEffect *e = &ctx->actors[actor];
    KiEffectBloodVmResult r = {0};
    r.local_a1 = r.stored20 = 0x8805e310u + e->pc;
    if (!r.local_a1) {
        return blood_vm_stop(r, KI_EFFECT_BLOOD_VM_IDLE_BOUNDARY, 0x880066f8u, 0);
    }
    if (e->timer >= 256) {
        e->timer = emitter_signed32((uint32_t)e->timer - 256u);
        goto returned;
    }
    for (unsigned steps = 0; steps < 128; ++steps) {
        uint8_t frame, operand;
#define BLOOD_VM_READ_BYTE(out, address_, pc_)                                                     \
    do {                                                                                           \
        uint8_t value_;                                                                            \
        if (!b || !b->read_program_byte || !b->read_program_byte(b->context, (address_), &value_)) \
            return blood_vm_stop(r, KI_EFFECT_BLOOD_VM_MISSING_READ, (pc_), (address_));           \
        (out) = value_;                                                                            \
    } while (0)
        BLOOD_VM_READ_BYTE(frame, r.local_a1, 0x880067a8u);
        BLOOD_VM_READ_BYTE(operand, r.local_a1 + 1u, 0x880067acu);
        if (frame) {
            uint16_t half;
            if (!b || !b->read_actor_rate_high ||
                !b->read_actor_rate_high(b->context, actor, &half)) {
                return blood_vm_stop(r, KI_EFFECT_BLOOD_VM_MISSING_READ, 0x880067b8u,
                                     0x8808bc42u + actor * 256u);
            }
            int32_t rate = emitter_signed16(half);
            r.local_a1 += 2u;
            if (rate <= 0) {
                return blood_vm_stop(r, KI_EFFECT_BLOOD_VM_UNSUPPORTED_RATE, 0x880067c4u,
                                     0x8808bc42u + actor * 256u);
            }
            uint32_t timer = (uint8_t)e->timer;
            e->frame = frame;
            e->pc = r.local_a1 - 0x8805e310u;
            r.stored20 = r.local_a1;
            timer += ((uint32_t)operand << 16) / (uint32_t)rate;
            timer -= 256u;
            e->timer = emitter_signed32(timer);
            if (e->timer >= 0) {
                goto returned;
            }
        } else if (operand == 16) {
            uint8_t position;
            BLOOD_VM_READ_BYTE(position, r.local_a1 + 2u, 0x88006c80u);
            if (position) {
                if (position > 32) {
                    return blood_vm_stop(r, KI_EFFECT_BLOOD_VM_UNSUPPORTED_ORDER, 0x88006cacu, 0);
                }
                uint32_t seen = 0;
                for (unsigned i = 0; i < 32; ++i) {
                    unsigned slot = ctx->order[i];
                    if (slot >= 32 || (seen & (1u << slot))) {
                        return blood_vm_stop(r, KI_EFFECT_BLOOD_VM_UNSUPPORTED_ORDER, 0x88006314u,
                                             0x880872a0u);
                    }
                    seen |= 1u << slot;
                }
                ki_effects_order(ctx, actor, position);
            }
            r.local_a1 += 4u;
        } else if (operand == 11) {
            uint8_t threshold;
            BLOOD_VM_READ_BYTE(threshold, r.local_a1 + 3u, 0x88006bacu);
            bool repeat = e->shadow_height > (int32_t)((uint32_t)threshold << 8) || e->vy >= 0;
            if (repeat) {
                uint8_t back;
                BLOOD_VM_READ_BYTE(back, r.local_a1 + 2u, 0x88006c60u);
                r.local_a1 -= back;
            } else {
                uint16_t lock;
                if (!b || !b->read_ultra_mode || !b->read_ultra_mode(b->context, &lock)) {
                    return blood_vm_stop(r, KI_EFFECT_BLOOD_VM_MISSING_READ, 0x88006bd4u,
                                         0x88089f12u);
                }
                /* Both raw lock values advance type17; the source read remains mandatory. */
                (void)lock;
                r.local_a1 += 4u;
            }
        } else if (operand == 20) {
            /* The script cleared +20; 0457C deletes the actor right away. */
            r.status = KI_EFFECT_BLOOD_VM_TERMINAL;
            r.stored20 = 0;
            memset(e, 0, sizeof(*e));
            return r;
        } else {
            return blood_vm_stop(r, KI_EFFECT_BLOOD_VM_UNSUPPORTED_OPCODE, 0x88006798u,
                                 0x88033900u + (uint32_t)operand * 4u);
        }
#undef BLOOD_VM_READ_BYTE
    }
    return blood_vm_stop(r, KI_EFFECT_BLOOD_VM_SAFETY_LIMIT, 0xffffffffu, r.local_a1);
returned:
    /*0457C also deletes a frame publication whose source cursor wrapped to0. */
    if (!r.stored20) {
        r.status = KI_EFFECT_BLOOD_VM_TERMINAL;
        memset(e, 0, sizeof(*e));
        return r;
    }
    r.status = KI_EFFECT_BLOOD_VM_RETURNED;
    if (!e->shadow_height) {
        e->speed = 0;
        e->decay = 0;
    } /* Reached04598 SW0,84. */
    return r;
}

KiEffectBloodResult ki_effects_blood_checked(KiEffectsState *ctx, unsigned actor,
                                             const KiEffectBloodPhaseBorrow *physical,
                                             const KiEffectBloodVmBorrow *vm) {
    KiEffectBloodResult r = {0};
    r.physical = ki_effects_blood_phase_checked(ctx, actor, physical);
    if (r.physical.status == KI_EFFECT_BLOOD_DELETED) {
        r.status = KI_EFFECT_BLOOD_CALL_DELETED;
        return r;
    }
    if (r.physical.status != KI_EFFECT_BLOOD_STOPPED_VM) {
        r.status = KI_EFFECT_BLOOD_CALL_PHASE_STOPPED;
        return r;
    }
    r.vm = blood_vm_tail_checked(ctx, actor, vm);
    r.status = r.vm.status == KI_EFFECT_BLOOD_VM_TERMINAL   ? KI_EFFECT_BLOOD_CALL_DELETED
               : r.vm.status == KI_EFFECT_BLOOD_VM_RETURNED ? KI_EFFECT_BLOOD_CALL_RETURNED
                                                            : KI_EFFECT_BLOOD_CALL_VM_STOPPED;
    return r;
}

static void script_init(KiEffectsState *ctx, const uint8_t *bank, KiEffect *e) {
    if (e->script >= (e->type == 30 ? KI_FX_SCRIPT_COUNT : 32) &&
        !(e->type == 20 && e->script == KI_EFFECT_LARGE_FLASH_SCRIPT)) {
        ++ctx->errors;
        e->type = 0;
        return;
    }
    const uint8_t *p = bank + KI_FX_SCRIPTS + e->script * 8;
    e->pc = le32(p) - 0x8805e310;
    e->group = p[4];
    e->flags = p[6];
    e->attack_class = p[7];
    e->frame = 0;
    e->timer = 0;
}

/* a96c: a bat hit or two-bat clash spawns a blood sprite that faces the initiating bat. */
void ki_effects_bat_clash(KiEffectsState *ctx, const uint8_t *bank, unsigned actor) {
    if (!bank) {
        return;
    }
    const KiEffect *bat = &ctx->actors[actor];
    /* Retain the origin before allocation can reuse the overflow slot. */
    int32_t x = bat->x, y = bat->y, z = bat->z;
    KiEffect *blood = &ctx->actors[ki_effects_allocate(ctx)];
    blood->type = 17;
    blood->script = 1;
    blood->victim = actor;
    blood->x = x;
    blood->y = y - 0xc00;
    blood->z = z;
    blood->vy = -0x100;
    blood->gravity = 0x60;
    blood->stretch_x = blood->stretch_y = 0x800;
    blood->rate = 0x01000100;
    script_init(ctx, bank, blood);
}

static void horizontal(KiEffect *e) {
    int amount = e->impulse ? e->impulse : e->speed;
    e->impulse = 0;
    e->x += (amount * e->dx) >> 8;
    e->z += (amount * e->dz) >> 8;
    e->speed = e->speed > 8 ? e->speed - 8 : 0;
}

/* X and Z on rooftops mirror the arcade world. Shift in the original
 * coordinate system before returning to the port's representation. */
static int32_t rooftop_delta(int32_t value) {
    return -((-value) >> 8);
}

static void rooftop_blood_horizontal(KiEffect *e) {
    unsigned amount = (uint16_t)(e->impulse ? e->impulse : e->speed), speed = (uint16_t)e->speed;
    if (!amount) {
        return;
    }
    e->impulse = 0;
    e->x += rooftop_delta((int32_t)amount * e->dx);
    e->z += rooftop_delta((int32_t)amount * e->dz);
    e->speed = emitter_signed16(speed > e->decay ? speed - e->decay : 0);
}

/* 04D90. The constructor impulse replaces speed on the first move only.
 * A second 04188 follows the floor test, without horizontal decay. */
static void trail_move(KiEffect *e, bool rooftop) {
    unsigned amount = (uint16_t)(e->impulse ? e->impulse : e->speed);
    e->impulse = 0;
    int x = (int)amount * e->dx, z = (int)amount * e->dz;
    e->x += rooftop ? rooftop_delta(x) : x >> 8;
    e->z += rooftop ? rooftop_delta(z) : z >> 8;
}

static int32_t project(KiEffect *e, const KiSimulation *s) {
    int32_t out[3] = {e->sx, e->sy, 0};
    ki_simulation_project_point(s, e->x, e->y, e->z, out);
    e->sx = out[0];
    e->sy = out[1];
    e->scale = out[2] >> 9;
    return out[2];
}

void ki_effects_project_point(const KiSimulation *s, int32_t x, int32_t y, int32_t z,
                              int32_t out[3]) {
    KiEffect e = {.x = x, .y = y, .z = z};
    out[2] = project(&e, s);
    out[0] = e.sx;
    out[1] = e.sy;
}

static unsigned particle_random(KiEffectsState *c, KiParticleRandom rng, void *u) {
    return rng ? rng(u) & 255 : random_byte(c);
}

/* 0ae3c: one spark in the first free slot and four random draws; a full pool
 * draws nothing. The arcade negates +74/78 for P2. On flat stages the facing
 * already carries that sign; on projected stages the fighter's motion axes
 * do. */
static void cinder_ember_spawn(KiEffectsState *pool, const KiSimulation *simulation,
                               unsigned player, KiParticleRandom random, void *user) {
    const KiFighter *fighter = &simulation->fighters[player];
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        KiParticle *spark = &pool->particles[i];
        if (spark->type) {
            continue;
        }
        int axis_x = fighter->motion_axis_x, axis_z = fighter->motion_axis_z;
        if (!axis_x && !axis_z) {
            axis_x = fighter->facing * (player ? -256 : 256);
        }
        if (player) {
            axis_x = -axis_x;
            axis_z = -axis_z;
        }
        int along = (int)(particle_random(pool, random, user) & 63) - 32;
        int across = (int)(particle_random(pool, random, user) & 31) - 15;
        unsigned height = particle_random(pool, random, user);
        unsigned speed = particle_random(pool, random, user);
        /* 0387c calls04188 before03c74. Native fighter finalization applies
         * that impact later, so sample its pending displacement here without
         * moving the fighter or consuming/decaying the impact twice. */
        int32_t x = fighter->x_q8, z = 68608 + fighter->depth_q8;
        int impact =
            fighter->impact_impulse_q8 ? fighter->impact_impulse_q8 : fighter->impact_speed_q8;
        bool projected = simulation->stage == KI1_STAGE_CANYON ||
                         simulation->stage == KI1_STAGE_COLISEUM ||
                         (simulation->stage >= KI1_STAGE_CASTLE_ROOFTOP &&
                          simulation->stage <= KI1_STAGE_SKY_PLATFORM);
        if (projected && (fighter->impact_axis_x || fighter->impact_axis_z)) {
            x += (int32_t)(((int64_t)impact * fighter->impact_axis_x) >> 8);
            z += (int32_t)(((int64_t)impact * fighter->impact_axis_z) >> 8);
        } else {
            x += impact * fighter->impact_direction;
        }
        *spark = (KiParticle){.type = 2,
                              .life = 19,
                              .color = 2,
                              .x = x + axis_x * along + axis_z * across,
                              .z = z + axis_z * along - axis_x * across,
                              .y = fighter->elevation_q8 + (int)height * 96,
                              .vy = 320 + speed * 2};
        return;
    }
}

void ki_effects_cinder_embers(KiEffectsState *pool, const KiSimulation *simulation, unsigned player,
                              unsigned clock, KiParticleRandom random, void *user) {
    if (simulation->fighters[player].character == KI_CHARACTER_CINDER && !(clock & 1)) {
        cinder_ember_spawn(pool, simulation, player, random, user);
    }
}

/* 0af3c: five real RNG draws; three intermediate offsets are never stored.
 * CP0 outcomes remain approximated by the existing deterministic native stream.
 * Called after walk selection, before status/finalization; the later slot runs
 * in this tick. Original type22 deliberately has no falling/drift/growth. */
void ki_effects_glacius_tail(KiEffectsState *c, KiSimulation *s, unsigned p, unsigned clock,
                             KiParticleRandom rng, void *u) {
    KiFighter *f = &s->fighters[p];
    if (f->character != KI_CHARACTER_GLACIUS || (clock & 15)) {
        return;
    }
    unsigned i = ki_effects_allocate(c);
    KiEffect *e = &c->actors[i];
    (void)particle_random(c, rng, u);
    (void)particle_random(c, rng, u);
    (void)particle_random(c, rng, u);
    unsigned height = particle_random(c, rng, u), choice = particle_random(c, rng, u);
    e->type = 22;
    e->color = 10;
    e->palette = 10;
    e->character = KI_CHARACTER_GLACIUS;
    e->owner = 0;
    /* 0387C calls 04188 before 03CE8 spawns frost. Sample the point
     * copied at 0AF7C and 0AFB0 before finalize_actor clips it. */
    int32_t depth;
    ki_simulation_impact_position(s, p, &e->x, &depth);
    e->z = 68608 + depth;
    e->y = f->elevation_q8 + (int32_t)(height << 6);
    e->facing = (choice & 4) ? 1 : -1;
    e->glow = 96;
    e->gravity = 24;
    e->script = (choice & 1) ? 10 : 11;
    f->walk_phase_q8 = (f->walk_phase_q8 & 0xff00) | (uint8_t)((choice & 64) - 32);
}

/* 0ad0c: first-free allocation; exhaustion drops the remaining burst. The
 * optional random source supplies only original random outputs for reference
 * replay. It never injects particle state or alters ordinary native play. */
void ki_effects_particle_burst(KiEffectsState *c, const uint8_t *bank, int32_t x, int32_t y,
                               int32_t z, unsigned intensity, unsigned colors, int dx, int dz,
                               bool mirrored, KiParticleRandom rng, void *u) {
    intensity &= 0x7f80;
    if (intensity < 0x380) {
        intensity = 0x380;
    }
    const uint8_t *d = bank + KI_FX_PARTICLE_DEFS + (intensity >> 7) * 6;
    unsigned count = d[3];
    for (unsigned i = 0; i < KI_PARTICLES && count; ++i) {
        KiParticle *p = &c->particles[i];
        if (p->type) {
            continue;
        }
        p->type = 1;
        p->life = d[5];
        p->color = colors;
        p->x = x;
        p->y = y;
        p->z = z;
        if (p->life == 20) {
            p->life += particle_random(c, rng, u) & 15;
        }
        unsigned r = particle_random(c, rng, u);
        if (r & 1) {
            p->color = colors >> 8;
        }
        p->vy = ((int)r + (int8_t)d[2]) * d[1];
        p->gravity = d[4];
        /* ADE0/ADFC sample arcade X and Z. The projectile bias is already
         * in native coordinates. Only the random component needs mirroring. */
        int scale = mirrored ? -d[0] : d[0];
        p->vx = ((int)particle_random(c, rng, u) - 128) * scale + dx;
        p->vz = ((int)particle_random(c, rng, u) - 128) * scale + dz;
        --count;
    }
}

void ki_effects_boss_burst(KiEffectsState *c, const uint8_t *bank, const KiSimulation *s,
                           unsigned owner, unsigned counter, unsigned kind, KiParticleRandom rng,
                           void *u) {
    unsigned angle = ((s->tick + 222) * 8) & 255;
    int co = bank[KI_FX_COSINES + (angle & 63)], sn = bank[KI_FX_COSINES + ((angle & 63) ^ 63)];
    if (angle >= 192) {
        int old = co;
        co = sn;
        sn = -old;
    } else if (angle >= 128) {
        co = -co;
        sn = -sn;
    } else if (angle >= 64) {
        int old = co;
        co = -sn;
        sn = old;
    }
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        KiParticle *p = &c->particles[i];
        if (p->type) {
            continue;
        }
        *p = (KiParticle){.type = 1,
                          .life = 40,
                          .x = s->fighters[owner].x_q8,
                          .z = 68608,
                          .y = s->fighters[owner].elevation_q8 + (kind ? 0x2000 : 0x9000)};
        p->vy = ((int)particle_random(c, rng, u) + 200 - 2 * (int)counter) * 7;
        (void)particle_random(c, rng, u);
        (void)particle_random(c, rng, u);
        p->vx = ((1792 * co) >> 8) >> 1;
        p->vz = (-1792 * sn) >> 8;
        return;
    }
}

/* a9f4: kind11 uses the original frame-width bytes already preserved within
 * the particle-definition bank (aa88-a726). Its collision center and burst
 * endpoint differ; ordinary shots contribute radius12 and their own position. */
static bool projectile_extent(const uint8_t *bank, const KiEffect *e, int32_t plane[4],
                              int *radius) {
    plane[0] = plane[2] = e->x;
    plane[1] = plane[3] = e->z;
    *radius = 12;
    if (e->kind != 11) {
        return true;
    }
    if (!bank || e->frame >= 24) {
        return false;
    }
    int r = bank[KI_FX_PARTICLE_DEFS + 0x362 + e->frame] - 5;
    plane[0] += e->dx * (r - 76);
    plane[1] += e->dz * (r - 76);
    plane[2] = plane[0] + e->dx * r;
    plane[3] = plane[1] + e->dz * r;
    *radius = r;
    return true;
}

bool ki_effects_projectile_overlap(const uint8_t *bank, const KiEffect *a, const KiEffect *b,
                                   bool mirrored, int32_t midpoint[2]) {
    int32_t pa[4], pb[4];
    int ra, rb;
    if (!projectile_extent(bank, a, pa, &ra) || !projectile_extent(bank, b, pb, &rb)) {
        return false;
    }
    /* a86c–a878 quantizes the signed arcade deltas before squaring. Recover
     * their signs on mirrored rooftops so subpixel edge contacts match. */
    int dx = (mirrored ? pb[0] - pa[0] : pa[0] - pb[0]) >> 8;
    int dz = (mirrored ? pb[1] - pa[1] : pa[1] - pb[1]) >> 8, dy = (a->y - b->y) >> 8;
    if (dx * dx + dz * dz > (ra + rb) * (ra + rb) || dy < -24 || dy > 24) {
        return false;
    }
    midpoint[0] = (pa[2] + pb[2]) >> 1;
    midpoint[1] = (pa[3] + pb[3]) >> 1;
    return true;
}

void ki_effects_projectile_impact(KiEffectsState *c, const uint8_t *bank, const KiEffect *e,
                                  bool mirrored, KiParticleRandom rng, void *u) {
    int32_t x = e->x, z = e->z;
    int dx = 0, dz = 0;
    unsigned intensity = (uint16_t)e->speed + 0x680;
    if (e->flags & 128) {
        unsigned amount = (uint16_t)e->speed;
        if (!(e->flags & 32)) {
            x += (0x1800 * e->dx) >> 8;
            z += (0x1800 * e->dz) >> 8;
        }
        dx = ((int)amount * e->dx) >> 8;
        dz = ((int)amount * e->dz) >> 8;
        x += dx;
        z += dz;
        if (e->flags & 32) {
            dx >>= 1;
            dz >>= 1;
        } else if (e->style) {
            dx *= 2;
            dz *= 2;
            intensity = e->style << 4;
        }
    }
    ki_effects_particle_burst(c, bank, x, e->y + 1024, z, intensity, e->color * 257, dx, dz,
                              mirrored, rng, u);
}

/* 054ec: type1/type2 particles step after actors, including new bursts. */
static void particle_tick(KiParticle *p, const KiSimulation *s) {
    if (!p->type || p->type == 3) {
        return;
    }
    if (!p->life) {
        memset(p, 0, sizeof(*p));
        return;
    }
    --p->life;
    ++p->phase;
    int vy = p->vy - p->gravity;
    p->vy = vy;
    p->y += vy;
    bool rooftop = s->stage >= KI1_STAGE_CASTLE_ROOFTOP && s->stage <= KI1_STAGE_SKY_PLATFORM;
    int32_t ground = ki_simulation_ground_at(s, p->x, p->z, 0);
    /* 05550..0557C: particles beyond the deck fall past the sampled
     * ground. 05548 still retires them below the world limit. */
    bool off_deck = (s->stage == KI1_STAGE_CANYON || s->stage == KI1_STAGE_COLISEUM) &&
                    (p->z < 208 * 256 || p->z >= 315 * 256);
    if (p->y < ground && p->y < -0x40000) {
        memset(p, 0, sizeof(*p));
        return;
    }
    if (p->y < ground && !off_deck) {
        p->y = ground;
        /* 558C/55A4 round down before reflecting the roof axes. */
        p->vx = rooftop ? -((-p->vx) >> 1) : p->vx >> 1;
        p->vz = rooftop ? -((-p->vz) >> 1) : p->vz >> 1;
        vy = (-p->vy) >> 1;
        if (vy < 385 && p->life >= 12) {
            p->life = 12;
        }
        p->vy = vy;
    }
    p->x += p->vx;
    p->z += p->vz;
    /* 055fc bypasses the flat-stage Z cap on projected rooftops. */
    if (!rooftop && p->z >= 0x18000) {
        p->z = 0x18000;
    }
}

/* The match starts at arcade clock 222, but Cinder's sparks have been running
 * since before then. A type 2 spark lives 19 steps plus its deletion tick, so
 * slots cycle every 20 ticks. Replaying clocks 200..221 gives the arcade's
 * starting life, phase and slot pattern. Positions come from the game's own
 * RNG, so they only approximate the arcade's. */
void ki_effects_cinder_bootstrap(KiEffectsState *pool, const KiSimulation *simulation) {
    if (simulation->fighters[0].character != KI_CHARACTER_CINDER &&
        simulation->fighters[1].character != KI_CHARACTER_CINDER) {
        return;
    }
    for (unsigned clock = 200; clock < 222; ++clock) {
        if (!(clock & 1)) {
            for (unsigned player = 0; player < 2; ++player) {
                if (simulation->fighters[player].character == KI_CHARACTER_CINDER) {
                    cinder_ember_spawn(pool, simulation, player, NULL, NULL);
                }
            }
        }
        for (unsigned i = 0; i < KI_PARTICLES; ++i) {
            particle_tick(&pool->particles[i], simulation);
        }
    }
}

/* 07878: first-free resource skull; creation does not step its orbit. */
void ki_effects_resource_spawn(KiEffectsState *c, const KiSimulation *s, unsigned owner,
                               unsigned count) {
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        KiParticle *p = &c->particles[i];
        if (p->type) {
            continue;
        }
        p->type = 3;
        p->resource_owner = owner;
        p->resource_index = count;
        p->resource_angle = 96;
        p->resource_radius = 252;
        p->y = s->fighters[owner].elevation_q8 + 0x7f00;
        return;
    }
}

/* 05628–057d4: resource count, spending flag, separate vertical target and
 * orbit clock belong to type3; ordinary particle lifetime/physics do not. */
void ki_effects_resource_tick(KiEffectsState *c, const uint8_t *bank, const KiSimulation *s,
                              const unsigned counts[2], const bool hidden[2]) {
    unsigned clock = s->tick + 221; /* Small-particle pass precedes the next clock edge. */
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        KiParticle *p = &c->particles[i];
        if (p->type != 3) {
            continue;
        }
        unsigned owner = p->resource_owner, count = counts[owner];
        const KiFighter *f = &s->fighters[owner];
        p->phase = (p->phase - 1) & 63;
        p->color = count >= 5 ? 0xa5 : 0x8d;
        int index = (int8_t)p->resource_index, radius = p->resource_radius, speed = 20;
        bool shrink = index < 0;
        if (index >= 0) {
            speed = 3;
            if (hidden[owner]) {
                if (radius < 193) {
                    radius += 6;
                }
                shrink = true;
            } else {
                if (count < (unsigned)index) {
                    p->resource_index |= 128;
                }
                if (radius >= 33) {
                    radius -= 3;
                    shrink = true;
                }
            }
        }
        if (shrink) {
            if (--radius < 0) {
                memset(p, 0, sizeof(*p));
                continue;
            }
            p->resource_radius = radius;
        }
        int angle = p->resource_angle;
        if (radius <= 64 && !(p->resource_index & 128)) {
            int target = bank[KI_FX_RESOURCE_ANGLES + count * 8 + p->resource_index];
            if (target != angle) {
                angle += target > angle ? 2 : -2;
                p->resource_angle = angle;
            }
        }
        unsigned orbit = (angle + speed * (clock & 255)) & 255;
        int co = bank[KI_FX_COSINES + (orbit & 63)], sn = bank[KI_FX_COSINES + ((orbit & 63) ^ 63)];
        if (orbit >= 192) {
            int old = co;
            co = sn;
            sn = -old;
        } else if (orbit >= 128) {
            co = -co;
            sn = -sn;
        } else if (orbit >= 64) {
            int old = co;
            co = -sn;
            sn = old;
        }
        p->x = f->x_q8 + radius * co;
        /* 05754 adds the owner's world Z before publishing the orbit. */
        p->z = 68608 + f->depth_q8 - radius * sn;
        int target = f->elevation_q8 +
                     ((int8_t)p->resource_index < 0 ? 0x7f00 : (f->crouching ? 0 : 0x1000)) +
                     0x1800;
        p->resource_target_y += (target - p->resource_target_y) >> 3;
        unsigned wave = (p->resource_angle + (clock >> 1)) & 255;
        if (wave >= 128) {
            wave ^= 255;
        }
        p->y = p->resource_target_y + (wave << 5);
    }
}

/* Later scripts were appended after the original ones, so older offsets
 * stay valid. */
static const uint8_t *effect_script(const uint8_t *bank, unsigned pc, unsigned count) {
    if (pc < 0x5f0 && count <= 0x5f0 - pc) {
        return bank + KI_FX_SCRIPTS + pc;
    }
    if (pc >= 0x5f0 && pc - 0x5f0 < KI_FX_SCRIPT_28_BYTES &&
        count <= KI_FX_SCRIPT_28_BYTES - (pc - 0x5f0)) {
        return bank + KI_FX_SCRIPT_28 + (pc - 0x5f0);
    }
    unsigned tail = pc - 0x690;
    if (tail < KI_FX_FINISHER_SCRIPTS_BYTES && count <= KI_FX_FINISHER_SCRIPTS_BYTES - tail) {
        return bank + KI_FX_FINISHER_SCRIPTS + tail;
    }
    return NULL;
}

/* TERMINAL means the script cleared +20 (06D8C) during this call. pc is an
 * offset into the bank (zero is valid), not the raw +20; the caller clears
 * the whole actor before any callback runs. */
typedef enum { KI_EFFECT_VM_LIVE, KI_EFFECT_VM_TERMINAL, KI_EFFECT_VM_ERROR } KiEffectVmResult;

static KiEffectVmResult vm(KiEffectsState *ctx, const uint8_t *bank, unsigned actor,
                           KiSimulation *s, KiSoundSink sound, void *sound_context,
                           unsigned suppression) {
    KiEffect *e = &ctx->actors[actor];
    if (e->timer >= 256) {
        e->timer -= 256;
        return KI_EFFECT_VM_LIVE;
    }
    for (unsigned steps = 0; steps < 128; ++steps) {
        const uint8_t *p = effect_script(bank, e->pc, 2);
        if (!p) {
            ++ctx->errors;
            e->type = 0;
            return KI_EFFECT_VM_ERROR;
        }
        if (p[0]) {
            e->frame = p[0];
            e->pc += 2;
            e->timer =
                (e->timer & 255) + ((unsigned)p[1] << 16) / (e->type == 22 ? 512 : 256) - 256;
            if (e->timer >= 0) {
                return KI_EFFECT_VM_LIVE;
            }
            continue;
        }
        if (p[1] != 20 && !effect_script(bank, e->pc, 4)) {
            ++ctx->errors;
            e->type = 0;
            return KI_EFFECT_VM_ERROR;
        }
        switch (p[1]) {
        case 11: {
            int32_t height = (e->type == 29 ||
                              (e->type == 17 &&
                               (rooftop_effects(s) || s->stage == KI1_STAGE_CASTLE_INTERIOR ||
                                s->stage == KI1_STAGE_CANYON || s->stage == KI1_STAGE_COLISEUM)))
                                 ? e->shadow_height
                                 : e->y;
            if (height > p[3] * 256 || e->vy >= 0) {
                e->pc -= p[2];
            } else {
                e->pc += 4;
            }
            break;
        }
        case 16:
            ki_effects_order(ctx, actor, p[2]);
            e->pc += 4;
            break;
        case 20:
            return KI_EFFECT_VM_TERMINAL;
        case 18:
            if (p[2] == 0x84) {
                e->speed = p[3];
            } else if (e->type == 30 && p[2] == 0x8e) {
                e->color = p[3];
            }
            /* Script34 stores the high bytes of the two sprite scales. */
            else if (e->type == 21 && e->script == KI_EFFECT_LARGE_FLASH_SCRIPT && p[2] == 0x59) {
                e->stretch_x = (e->stretch_x & 255u) | ((unsigned)p[3] << 8);
            } else if (e->type == 21 && e->script == KI_EFFECT_LARGE_FLASH_SCRIPT && p[2] == 0x5b) {
                e->stretch_y = (e->stretch_y & 255u) | ((unsigned)p[3] << 8);
            } else {
                ++ctx->errors;
                e->type = 0;
                return KI_EFFECT_VM_ERROR;
            }
            e->pc += 4;
            break;
        case 33:
            if (e->type != 30) {
                ++ctx->errors;
                e->type = 0;
                return KI_EFFECT_VM_ERROR;
            }
            e->glow = p[2];
            e->pc += 4;
            break;
        case 45:
            if (e->type != 30) {
                ++ctx->errors;
                e->type = 0;
                return KI_EFFECT_VM_ERROR;
            }
            if (sound) {
                KiSoundEvent event = {s->tick,      0x8805e310 + e->pc, effect_le16(p + 2),
                                      e->character, e->owner,           1,
                                      suppression};
                sound(sound_context, &event);
            }
            e->pc += 4;
            break;
        case 7: {
            unsigned next = (e->pc + 8) & ~3u;
            const uint8_t *target = effect_script(bank, next - 4, 4);
            if (!target) {
                ++ctx->errors;
                e->type = 0;
                return KI_EFFECT_VM_ERROR;
            }
            e->pc = le32(target) - 0x8805e310;
            break;
        }
        case 37:
            if (e->type == 30) {
                ki_simulation_shake_now(s, p[2]);
            } else {
                ki_simulation_shake(s, p[2]);
            }
            e->pc += 4;
            break;
        default:
            ++ctx->errors;
            e->type = 0;
            return KI_EFFECT_VM_ERROR;
        }
    }
    ++ctx->errors;
    e->type = 0;
    return KI_EFFECT_VM_ERROR;
}

void ki_effects_spawn_from(KiEffectsState *ctx, const uint8_t *bank, const KiSimulation *s,
                           unsigned attacker, unsigned victim, unsigned chain,
                           const uint8_t response[32], bool blocked, const KiFighter *source) {
    int direction = s->fighters[1].x_q8 >= s->fighters[0].x_q8 ? 256 : -256;
    bool rooftop = s->stage >= KI1_STAGE_CASTLE_ROOFTOP && s->stage <= KI1_STAGE_SKY_PLATFORM;
    int axis_x = rooftop ? s->axis_x : direction, axis_z = rooftop ? s->axis_z : 0;
    if (response[11]) {
        unsigned i = ki_effects_allocate(ctx);
        KiEffect *e = &ctx->actors[i];
        const uint8_t *d = bank + KI_FX_BLOOD_DEFS + response[11] * 10;
        static const unsigned offsets[KI_CHARACTER_COUNT] = {
            [KI_CHARACTER_COMBO] = KI_FX_ANATOMY,
            [KI_CHARACTER_FULGORE] = KI_FX_ANATOMY + 51,
            [KI_CHARACTER_SABREWULF] = KI_FX_ANATOMY_SABREWULF,
            [KI_CHARACTER_JAGO] = KI_FX_ANATOMY_JAGO,
            [KI_CHARACTER_ORCHID] = KI_FX_ANATOMY_ORCHID,
            [KI_CHARACTER_THUNDER] = KI_FX_ANATOMY_THUNDER,
            [KI_CHARACTER_GLACIUS] = KI_FX_ANATOMY_GLACIUS,
            [KI_CHARACTER_CINDER] = KI_FX_ANATOMY_CINDER,
            [KI_CHARACTER_RIPTOR] = KI_FX_ANATOMY_RIPTOR,
            [KI_CHARACTER_SPINAL] = KI_FX_ANATOMY_SPINAL,
            [KI_CHARACTER_EYEDOL] = KI_FX_ANATOMY_EYEDOL_PREFIX,
        };
        /* A420..A448 read three consecutive bytes. Eyedol's entry 14
         * crosses the packed bank boundary after its first byte. */
        unsigned character = s->fighters[victim].character;
        if (character >= KI_CHARACTER_COUNT) {
            ++ctx->errors;
            return;
        }
        uint8_t a[3];
        for (unsigned j = 0; j < 3; ++j) {
            unsigned at = response[9] * 3u + j;
            a[j] = character == KI_CHARACTER_EYEDOL && at >= KI_FX_ANATOMY_EYEDOL_PREFIX_BYTES
                       ? bank[KI_FX_STATUS_DEFS + at - KI_FX_ANATOMY_EYEDOL_PREFIX_BYTES]
                       : bank[offsets[character] + at];
        }
        e->type = 16;
        e->victim = victim;
        e->dx = victim ? -axis_x : axis_x;
        e->dz = victim ? -axis_z : axis_z;
        e->speed = (int16_t)effect_le16(d);
        e->vy = (int16_t)effect_le16(d + 2);
        e->script = d[4];
        e->count = d[5] + bank[KI_FX_BLOOD_BONUS + (chain < 15 ? chain : 15)];
        e->spread_speed = d[6];
        e->spread_y = d[7];
        e->angle_min = d[8];
        e->angle_max = d[9];
        e->offset_x = (int8_t)a[0];
        e->offset_y = a[1];
        e->palette = a[2];
        e->decay = 8; /* Reached0A474 SH, not a default for imported/other types. */
    }
    if (response[25]) {
        unsigned i = ki_effects_allocate(ctx);
        KiEffect *e = &ctx->actors[i];
        const KiFighter *f = source;
        int distance = (int8_t)response[25];
        e->dx = attacker ? -axis_x : axis_x;
        e->dz = attacker ? -axis_z : axis_z;
        if (distance < 0) {
            distance = -distance;
            e->dx = -e->dx;
            e->dz = -e->dz;
        }
        e->type = 20;
        e->script = bank[KI_FX_FLASH_TYPES + (response[24] & 15)];
        e->x = f->x_q8;
        /* A5C0 copies source +8. A projectile can be off the
         * fighter plane even when the stage has a flat axis. */
        e->z = 68608 + f->depth_q8;
        int height = response[26];
        if (height >= 240) {
            height = -(height ^ 255);
        }
        e->y = f->elevation_q8 + height * 256;
        e->impulse = distance * 256;
        e->facing = f->facing;
        e->palette = blocked ? 1 : 0; /* 0x8800a5a8 */
    }
}

/* Original a2e4: reaction status is separate from the immediate hit flash. */
void ki_effects_status_hit(KiEffectsState *ctx, const uint8_t *bank, const KiSimulation *s,
                           unsigned victim, const uint8_t r[32], unsigned color,
                           const KiFighter *source) {
    if (!r[29]) {
        return;
    }
    const uint8_t *d = bank + KI_FX_STATUS_DEFS + (r[29] & 15) * 8;
    KiHitStatus *h = &ctx->status[victim];
    h->ticks = d[0];
    h->phase = d[1];
    int height = source->elevation_q8 - s->fighters[victim].elevation_q8;
    h->height = (r[19] & 64) ? r[26] : (height > 0 ? height >> 8 : 0);
    if (r[29] >> 4) {
        color = bank[KI_FX_STATUS_COLORS + (r[29] >> 4)];
    }
    h->color = color + (d[2] << 5);
}

/* 03d30/b1fc: decrement first, advance the packed phase, then emit into
 * the shared actor pool before viewport clamping. Recoil is pending in the
 * native finalize phase, so use its unclamped result as the spawn origin.
 * Emission and the new actor's first step share a tick. */
void ki_effects_status_tick(KiEffectsState *ctx, const uint8_t *bank, const KiSimulation *s,
                            unsigned p) {
    KiHitStatus *h = &ctx->status[p];
    if (!h->ticks) {
        return;
    }
    --h->ticks;
    unsigned phase = h->phase + 16;
    h->phase = phase;
    if ((phase >> 4) < (phase & 15)) {
        return;
    }
    h->phase = phase & 15;
    unsigned i = ki_effects_allocate(ctx);
    KiEffect *e = &ctx->actors[i];
    const KiFighter *f = &s->fighters[p];
    e->type = 26;
    e->palette = h->color & 31;
    e->glow = 0x60;
    e->script = 12;
    bool rooftop = s->stage >= KI1_STAGE_CASTLE_ROOFTOP && s->stage <= KI1_STAGE_SKY_PLATFORM;
    int impact = f->impact_impulse_q8 ? f->impact_impulse_q8 : f->impact_speed_q8;
    e->x = f->x_q8;
    e->z = 68608;
    e->y = f->elevation_q8 + h->height * 256;
    if (rooftop) {
        /* b224–b24c copies the fighter's post-impact position and motion axis. */
        e->x += (int32_t)(((int64_t)impact * f->impact_axis_x) >> 8);
        e->z += f->depth_q8 + (int32_t)(((int64_t)impact * f->impact_axis_z) >> 8);
        e->dx = p ? f->motion_axis_x : -f->motion_axis_x;
        e->dz = p ? f->motion_axis_z : -f->motion_axis_z;
    } else {
        e->x += impact * f->impact_direction;
        int direction = s->fighters[1].x_q8 >= s->fighters[0].x_q8 ? 256 : -256;
        e->dx = p ? direction : -direction;
    }
    e->speed = h->ticks * 8;
    e->impulse = h->ticks * 64 - 3072;
    e->stretch_x = e->stretch_y = h->ticks >= 26 ? 4096 : h->ticks * 64 + 2048;
    e->facing = 1;
    e->gravity = -10;
    e->vy = 160;
    script_init(ctx, bank, e);
}

static void emit_with_random(KiEffectsState *ctx, const uint8_t *bank, unsigned actor,
                             const KiSimulation *s, unsigned ry, unsigned rs, unsigned ra) {
    KiEffect *e = &ctx->actors[actor];
    unsigned i = ki_effects_allocate(ctx);
    KiEffect *p = &ctx->actors[i];
    const KiFighter *f = &s->fighters[e->victim];
    int angle = e->angle_min + (((int)e->angle_max - e->angle_min) * (int)ra >> 8);
    if (f->facing < 0) {
        angle = -angle;
    }
    angle &= 255;
    int c = bank[KI_FX_COSINES + (angle & 63)], sn = bank[KI_FX_COSINES + ((angle & 63) ^ 63)];
    if (angle >= 192) {
        int old = c;
        c = sn;
        sn = -old;
    } else if (angle >= 128) {
        c = -c;
        sn = -sn;
    } else if (angle >= 64) {
        int old = c;
        c = -sn;
        sn = old;
    }
    bool rooftop = rooftop_effects(s);
    int dx = e->dx * c + e->dz * sn, dz = e->dz * c - e->dx * sn;
    p->type = 17;
    p->stretch_x = p->stretch_y = 4096; /* 042B0 writes both halves at +58. */
    p->victim = e->victim;
    p->palette = e->palette;
    p->dx = rooftop ? rooftop_delta(dx) : dx >> 8;
    p->dz = rooftop ? rooftop_delta(dz) : dz >> 8;
    p->decay = e->decay; /* 042E4/042F0: alias reads allocator-cleared0. */
    p->speed = e->speed + ((rs * e->spread_speed) >> 4);
    p->script = e->script;
    int axis_x = rooftop ? s->axis_x : s->fighters[1].x_q8 >= s->fighters[0].x_q8 ? 256 : -256;
    int axis_z = rooftop ? s->axis_z : 0, offset = e->offset_x;
    if (e->victim) {
        offset = -offset;
    }
    /* 0430c–0433c applies the signed anatomy offset to both world axes. */
    p->x = f->x_q8 + axis_x * offset;
    p->z = 68608 + (rooftop ? f->depth_q8 : 0) + axis_z * offset;
    int height = e->offset_y;
    if (height >= 208) {
        height = -(height ^ 255);
    }
    p->y = f->elevation_q8 + height * 256;
    p->vy = e->vy ? e->vy + ((ry * e->spread_y) >> 4) : 0;
    p->gravity = e->vy ? 80 : 0;
    script_init(ctx, bank, p);
    if (!--e->count) {
        e->type = 0;
    }
}

void ki_effects_tick_actors_sound(KiEffectsState *ctx, const uint8_t *bank, KiSimulation *s,
                                  void *u, void (*actor_tick)(void *, KiSimulation *, unsigned),
                                  KiSoundSink sound, void *sound_context, unsigned suppression) {
    ki_effects_tick_actors_random(ctx, bank, s, u, actor_tick, sound, sound_context, suppression,
                                  NULL, NULL);
}

void ki_effects_tick_actors_random(KiEffectsState *ctx, const uint8_t *bank, KiSimulation *s,
                                   void *u, void (*actor_tick)(void *, KiSimulation *, unsigned),
                                   KiSoundSink sound, void *sound_context, unsigned suppression,
                                   KiCpuAiRandom random, void *random_context) {
    ki_effects_advance_actors(ctx, bank, s, u, actor_tick, sound, sound_context, suppression,
                              random, random_context, true, NULL);
}

void ki_effects_advance_actors(KiEffectsState *ctx, const uint8_t *bank, KiSimulation *s, void *u,
                               void (*actor_tick)(void *, KiSimulation *, unsigned),
                               KiSoundSink sound, void *sound_context, unsigned suppression,
                               KiCpuAiRandom random, void *random_context, bool project_now,
                               const KiActorWorkHooks *work) {
    /* 044E8..044F0 read the source's previous projection. A returning bat
     * can precede its droplet in the loop and already have a new sx. */
    int32_t prior_x[32];
    for (unsigned i = 2; i < 32; ++i) {
        KiEffect *e = &ctx->actors[i];
        prior_x[i] = e->sx;
        if (work && work->effect && e->type != 16) {
            work->effect(work->context, s, i, bank, prior_x, 0);
        }
        if ((e->type == 18 || e->type == 19) && actor_tick) {
            actor_tick(u, s, i);
        }
        if ((e->type == 23 || e->type == 24) && e->variant) {
            /* 04E94 and 04EF4 sample the preceding projected X. The scene
             * renderer owns the art, but these slots share painter order. */
            int x = e->sx >> 16;
            e->group = e->type == 23 ? 1 : 2;
            e->frame = e->type == 23 ? 1 + (unsigned)(x < 0 ? 0 : x > 319 ? 319 : x) / 16 : 1;
            ki_effects_order(ctx, i, e->variant);
            continue;
        }
        if (e->type == 31) { /* 04fd8: phase21..31; delete at32, no physics or VM. */
            /* 04FE4->045AC->054D0 clears the complete actor, including retained68. */
            if (++e->timer == 32) {
                memset(e, 0, sizeof(*e));
                continue;
            }
            ki_effects_order(ctx, i, e->timer);
        }
        if (e->type == 32) { /* 04ffc: the copied pose rises with the constructor's zero gravity. */
            uint32_t y = (uint32_t)e->y + (uint32_t)e->vy;
            memcpy(&e->y, &y, sizeof y);
        }
        if (e->type == 30) { /* 04f14: init, physics, VM, then copy the live source pose. */
            if (e->script) {
                script_init(ctx, bank, e);
                e->kind = e->group;
                e->script = 0;
            }
            e->vy -= e->gravity;
            e->y += e->vy;
            if (e->y <= 0) {
                e->y = 0;
                e->vy = -1536;
            }
            e->shadow_height = e->y;
            int amount = e->impulse ? e->impulse : (uint16_t)e->speed;
            e->impulse = 0;
            e->x += (amount * e->dx) >> 8;
            e->z += (amount * e->dz) >> 8;
            if (vm(ctx, bank, i, s, sound, sound_context, suppression) == KI_EFFECT_VM_TERMINAL) {
                memset(e, 0, sizeof(*e));
                continue;
            }
            if (e->type && actor_tick) {
                actor_tick(u, s, i);
            }
        }
        if (e->type == 22) {
            if (e->script) {
                script_init(ctx, bank, e);
                e->script = 0;
            }
            if (e->y < 0) {
                e->y = 0; /* Stage3 floor; no vertical/horizontal physics. */
            }
            if (vm(ctx, bank, i, s, sound, sound_context, suppression) == KI_EFFECT_VM_TERMINAL) {
                memset(e, 0, sizeof(*e));
                continue;
            }
        }
        if (e->type == 16) {
            /* 420C, 4228 and 4244 consume the low byte in actor order. */
            unsigned ry = random ? random(random_context) & 255u : random_byte(ctx);
            unsigned rs = random ? random(random_context) & 255u : random_byte(ctx);
            unsigned ra = random ? random(random_context) & 255u : random_byte(ctx);
            /* 04288: Spinal consumes the spread draws, then cancels before allocation. */
            if (s->fighters[e->victim].character == KI_CHARACTER_SPINAL) {
                memset(e, 0, sizeof(*e));
                continue;
            }
            if (work && work->effect) {
                work->effect(work->context, s, i, bank, prior_x, ra);
            }
            emit_with_random(ctx, bank, i, s, ry, rs, ra);
            continue;
        }
        if (e->type == 29) {
            if (!e->pc) {
                script_init(ctx, bank, e);
                if (!e->type) {
                    continue;
                }
            }
            bool rooftop = rooftop_effects(s);
            trail_move(e, rooftop);
            if (e->speed < 0) {
                e->speed = -e->speed;
                e->dx = -e->dx;
                e->dz = -e->dz;
            }
            if (!e->shadow_height && e->frame) {
                e->speed = 0;
            }
            e->vy -= e->gravity;
            e->y += e->vy;
            int ground = ki_simulation_ground_at(s, e->x, e->z, 0);
            if (e->y <= ground) {
                e->y = ground;
                e->vy = -1536;
            }
            e->shadow_height = e->y - ground;
            trail_move(e, rooftop);
            if (vm(ctx, bank, i, s, sound, sound_context, suppression) == KI_EFFECT_VM_TERMINAL) {
                memset(e, 0, sizeof(*e));
                continue;
            }
        } else if (e->type == 26) {
            int amount = e->impulse ? e->impulse : (uint16_t)e->speed;
            e->impulse = 0;
            e->x += (amount * e->dx) >> 8;
            e->z += (amount * e->dz) >> 8;
            e->vy -= e->gravity;
            e->y += e->vy;
            KiEffectVmResult result = vm(ctx, bank, i, s, sound, sound_context, suppression);
            e->stretch_y += 128; /* 04E6C..04E74 precedes the source script-zero test. */
            if (result == KI_EFFECT_VM_TERMINAL) {
                memset(e, 0, sizeof(*e));
                continue;
            }
        } else if (e->type == 20) {
            script_init(ctx, bank, e);
            e->type = 21;
            horizontal(e);
            if (vm(ctx, bank, i, s, sound, sound_context, suppression) == KI_EFFECT_VM_TERMINAL) {
                memset(e, 0, sizeof(*e));
                continue;
            }
        } else if (e->type == 17) {
            bool rooftop = rooftop_effects(s);
            int32_t threshold = 4352;
            if (rooftop) {
                /* 04448..04464: compare to the retained fighter scale mean plus 1/16. */
                unsigned mean = (s->prior_fighters[0].projection_scale +
                                 s->prior_fighters[1].projection_scale) >>
                                1;
                threshold = mean + (mean >> 4);
            }
            if (e->scale) {
                ki_effects_order(ctx, i, e->scale >= threshold ? 1 : 28);
            }
            int32_t source_x = e->victim < 2   ? ctx->previous_fighter_x[e->victim]
                               : e->victim < i ? prior_x[e->victim]
                                               : ctx->actors[e->victim].sx;
            e->facing = e->sx >= source_x ? 1 : -1;
            if ((e->sy >> 16) >= 291) {
                memset(e, 0, sizeof(*e));
                continue;
            } /* 04510->045AC->054D0. */
            e->vy -= e->gravity;
            e->y += e->vy;
            /* 0455C/04564 sample the ground before horizontal motion.
             * Castle Interior droplets can cross a stair independently. */
            int32_t ground = rooftop || s->stage == KI1_STAGE_CASTLE_INTERIOR
                                 ? ki_simulation_ground_at(s, e->x, e->z, 0)
                                 : 0;
            /* 04554 jumps to 0453C on both stage 5 variants, bypassing both floor helpers. */
            bool canyon = s->stage == KI1_STAGE_CANYON || s->stage == KI1_STAGE_COLISEUM;
            if (!canyon && e->y <= ground) {
                e->y = ground;
                e->vy = -1536;
            }
            e->shadow_height = canyon ? 0x2000 : e->y - ground;
            if (rooftop) {
                rooftop_blood_horizontal(e);
            } else {
                horizontal(e);
            }
            if (vm(ctx, bank, i, s, sound, sound_context, suppression) == KI_EFFECT_VM_TERMINAL) {
                memset(e, 0, sizeof(*e));
                continue;
            }
            if (!canyon && e->y == ground) {
                e->speed = 0;
                e->decay = 0;
            } /* 04598 SW0,84 clears both halves. */
        } else if (e->type == 21) {
            if (vm(ctx, bank, i, s, sound, sound_context, suppression) == KI_EFFECT_VM_TERMINAL) {
                memset(e, 0, sizeof(*e));
                continue;
            }
        }
        if (e->type == 17 || e->type == 21 || e->type == 26 || e->type == 18 || e->type == 30 ||
            e->type == 31 || e->type == 32 || e->type == 22 || e->type == 29) {
            if (project_now) {
                project(e, s);
            }
        }
    }
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        particle_tick(&ctx->particles[i], s);
    }
    ctx->active = 0;
    for (unsigned i = 2; i < 32; ++i) {
        ctx->active += !!ctx->actors[i].type;
    }
    if (ctx->active > ctx->peak) {
        ctx->peak = ctx->active;
    }
}

void ki_effects_project(KiEffectsState *ctx, const KiSimulation *s) {
    for (unsigned i = 2; i < 32; ++i) {
        if (ctx->actors[i].type == 17 || ctx->actors[i].type == 21 || ctx->actors[i].type == 26 ||
            ctx->actors[i].type == 18 || ctx->actors[i].type == 30 || ctx->actors[i].type == 31 ||
            ctx->actors[i].type == 32 || ctx->actors[i].type == 22 || ctx->actors[i].type == 23 ||
            ctx->actors[i].type == 24 || ctx->actors[i].type == 29) {
            project(&ctx->actors[i], s);
            /* 0120C skips the scale conversion for fixed-size scenery. */
            if ((ctx->actors[i].type == 23 || ctx->actors[i].type == 24) && ctx->actors[i].style) {
                ctx->actors[i].scale = 4096;
            }
        }
    }
}

void ki_effects_tick_actors(KiEffectsState *c, const uint8_t *b, KiSimulation *s, void *u,
                            void (*actor_tick)(void *, KiSimulation *, unsigned)) {
    ki_effects_tick_actors_sound(c, b, s, u, actor_tick, NULL, NULL, 0);
}

void ki_effects_tick(KiEffectsState *c, const uint8_t *b, KiSimulation *s) {
    ki_effects_tick_actors(c, b, s, NULL, NULL);
}

void ki_effects_spawn(KiEffectsState *c, const uint8_t *b, const KiSimulation *s, unsigned a,
                      unsigned v, unsigned chain, const uint8_t r[32], bool blocked) {
    ki_effects_spawn_from(c, b, s, a, v, chain, r, blocked, &s->fighters[a]);
}
