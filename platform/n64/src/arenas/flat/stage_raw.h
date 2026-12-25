/* Fixed RGBA16 copy command emitter. Hardware formats from the installed
 * libdragon raw API; preserve load/tile/pipe barriers and copy-cycle endpoints. */
#pragma once
#ifndef KI_STAGE_RAW_WORDS
#define KI_STAGE_RAW_WORDS 4096
#endif
#ifndef KI_STAGE_RAW_DYNAMIC
#define KI_STAGE_RAW_DYNAMIC 0
#endif
#if KI_STAGE_RAW_DYNAMIC
static uint64_t *stage_raw_words;
#else
static _Alignas(64) uint64_t stage_raw_words[KI_STAGE_RAW_WORDS];
#endif
static unsigned stage_raw_count, stage_raw_pieces, stage_raw_calls, stage_raw_fallbacks;
static bool stage_raw_active, stage_raw_overflow;
static unsigned stage_raw_max_words;

static void stage_raw_emit(uint32_t high, uint32_t low) {
    if (stage_raw_count >= KI_STAGE_RAW_WORDS) {
        stage_raw_overflow = true;
        return;
    }
    stage_raw_words[stage_raw_count++] = ((uint64_t)high << 32) | low;
}

static inline void stage_raw_piece(const surface_t *s, int dx, int dy, int sx, int sy, int n,
                                   int h) {
    unsigned pitch = (n * 2 + 7) & ~7u;
    stage_raw_emit(0xe7000000, 0); /* SYNC_PIPE: previous primitive is complete. */
    stage_raw_emit(0xfd100000 | (s->stride / 2 - 1), PhysicalAddr(s->buffer));
    stage_raw_emit(0xe8000000, 0); /* SYNC_TILE before changing tile0. */
    stage_raw_emit(0xf5100000 | ((pitch / 8) << 9), 0x00080200);
    stage_raw_emit(0xe6000000, 0); /* SYNC_LOAD before loading TMEM. */
    stage_raw_emit(0xf4000000 | ((unsigned)sx * 4 << 12) | ((unsigned)sy * 4),
                   ((unsigned)(sx + n - 1) * 4 << 12) | ((unsigned)(sy + h - 1) * 4));
    stage_raw_emit(0xe8000000, 0);
    stage_raw_emit(0xf2000000 | ((unsigned)sx * 4 << 12) | ((unsigned)sy * 4),
                   ((unsigned)(sx + n - 1) * 4 << 12) | ((unsigned)(sy + h - 1) * 4));
    stage_raw_emit(0xe4000000 | ((unsigned)(dx + n - 1) * 4 << 12) | ((unsigned)(dy + h - 1) * 4),
                   ((unsigned)dx * 4 << 12) | ((unsigned)dy * 4));
    stage_raw_emit(((unsigned)sx * 32 << 16) | ((unsigned)sy * 32), 0x10000400);
    ++stage_raw_pieces;
}
