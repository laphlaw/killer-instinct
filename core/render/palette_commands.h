/* Arcade palette and scene-load commands, reduced to the values the game
 * needs: the palette cache pointer, two scratch bytes that gameplay reads,
 * and the disk load plans for palettes and scenes. Pixels are not copied;
 * each command reports the arcade addresses it read and stored. */

#ifndef KI_PALETTE_COMMANDS_H
#define KI_PALETTE_COMMANDS_H
#include <stdbool.h>
#include <stdint.h>

/* The palette cache pointer (0x880359c8) and two palette scratch bytes that
 * gameplay reads (0x88090001 and 0x88090049). The caller sets their starting
 * values. This is not the palette itself. */
typedef struct {
    uint32_t source_cache_359c8;
    uint8_t scratch_01; /* meaning unknown */
    uint8_t scratch_49; /* meaning unknown */
} KiPaletteCommandState;

typedef bool (*KiPaletteRead64)(void *context, uint32_t source_address, uint64_t *value);

typedef enum {
    KI_PALETTE_COMMAND_BAD_CONTEXT,
    KI_PALETTE_COMMAND_COMPLETE,
    KI_PALETTE_COMMAND_STOPPED
} KiPaletteCommandStatus;

typedef enum {
    KI_PALETTE_PUBLICATION_NONE,
    KI_PALETTE_PUBLICATION_CACHE,
    KI_PALETTE_PUBLICATION_01,
    KI_PALETTE_PUBLICATION_49
} KiPalettePublication;

typedef struct {
    KiPaletteCommandStatus status;
    uint32_t raw_gp, selected_source;
    uint32_t source_pc, read_address;
    unsigned completed_groups;
    /* The last store to one of the three fields above, not every scratch store. */
    KiPalettePublication last_publication;
    uint32_t publication_pc, publication_address, publication_value;
} KiPaletteCommandResult;

/* 0x88001ffc: copy a palette row. Stores the cache pointer, then makes all 32
 * doubleword loads in order, updating the scratch bytes from groups 0 and 9.
 * A NULL context is fine if the reader accepts it. NULL state is
 * BAD_CONTEXT. A NULL reader stops at the first load, after the cache
 * store, like a false first read. STOPPED keeps the stores made before it;
 * restore the state before retrying or running another palette command.
 * The arcade AI mode uses it to fill the scratch bytes. */
KiPaletteCommandResult ki_palette_copy_row_projection(KiPaletteCommandState *state, uint32_t raw_gp,
                                                      KiPaletteRead64 read64, void *context);

typedef bool (*KiPaletteRead32)(void *context, uint32_t source_address, uint32_t *value);
/* Reads the table base at 0x880359dc; nothing else. */
typedef bool (*KiPaletteReadTableBase359dc)(void *context, uint32_t *value);
/* 0x8801905c: copy a palette given by pointer. The low 3 bits of the pointer
 * are flags and are masked off; if the pointer equals the cache, nothing is
 * copied. A missing reader stops only at the load at 0x88019098, after the
 * cache store. */
KiPaletteCommandResult ki_palette_copy_pointer_projection(KiPaletteCommandState *state,
                                                          uint32_t raw_gp, KiPaletteRead32 read32,
                                                          void *context);
/* 0x880190d0: copy a palette given by table index. Reads the table base at
 * 0x880190e4 and the entry at 0x880190fc, then compares with the cache.
 * selected_source is valid only once the entry was read. Word reads must be
 * aligned; an unaligned one stops at that load without calling the reader.
 * A cache hit reads the table but no palette data. The pointer's low bits
 * are not masked here. */
KiPaletteCommandResult ki_palette_copy_table_projection(KiPaletteCommandState *state,
                                                        uint32_t raw_gp,
                                                        KiPaletteReadTableBase359dc read_table_base,
                                                        void *table_context, KiPaletteRead32 read32,
                                                        void *context);
/* 0x88001b58: the gray palette. Leaves scratch byte 01 and the cache alone and
 * sets byte 49 at the SH at 0x88001b6c. completed_groups counts the 127
 * halfword stores; source_pc is the J at 0x88001b88 toward 0x88001bf8.
 * raw_gp, selected_source and read_address do not apply.
 * As with the row copy, restore the state before retrying after a stop. A
 * COMPLETE cache hit has zero groups and no named store; a direct hit has no
 * read_address. None of these commands model the registers the arcade saves
 * to scratch memory. */
KiPaletteCommandResult ki_palette_gray_projection(KiPaletteCommandState *state);

typedef enum {
    KI_PALETTE_BODY_NONE,
    KI_PALETTE_BODY_ROW,
    KI_PALETTE_BODY_NEGATIVE_TAIL,
    KI_PALETTE_BODY_GRAY
} KiPaletteBodyRoute;

typedef struct {
    uint32_t source_pc, destination_address;
    uint64_t value;
} KiPaletteTailPublication;

typedef struct {
    KiPaletteCommandStatus status;
    uint8_t body_palette; /* arcade +0x8C */
    KiPaletteBodyRoute route;
    uint32_t source_pc, read_address;
    KiPaletteCommandResult base;
    unsigned completed_tail;
    /* Values the arcade stores with SD to memory the game does not keep. */
    KiPaletteTailPublication tail[2];
} KiPaletteBodyResult;

/* 0x88001ba0 up to 0x88001bf8: pick a fighter's body palette. body_palette is
 * the byte the arcade loads from +0x8C. The stack and 0x7B40 saves at
 * 0x88001b90 and the draw that follows are not included. 0xFF is the gray
 * palette and needs no reader. Every other value makes all 32 row loads;
 * 0x80..0xFE (negative) then load +F8/F0 again, even when the tail picks 67.
 * tail[] records those stores for diagnostics. STOPPED keeps earlier stores;
 * restore the state before retrying. COMPLETE means 0x88001bf8 was reached.
 * Not yet called by the game. */
KiPaletteBodyResult ki_palette_body_projection(KiPaletteCommandState *state,
                                               uint8_t body_palette /* arcade +0x8C */,
                                               KiPaletteRead64 read64, void *context);

/* The two arcade slots for one asset index, at 0x88090100 and 0x88090144 plus
 * the index. The caller supplies their values. */
typedef struct {
    uint32_t body_base_90100, secondary_base_90144;
} KiPaletteAssetLoadSlots;

typedef enum {
    KI_PALETTE_ASSET_PUBLICATION_NONE,
    KI_PALETTE_ASSET_PUBLICATION_SECONDARY,
    KI_PALETTE_ASSET_PUBLICATION_BODY
} KiPaletteAssetPublication;

typedef struct {
    KiPaletteCommandStatus status;
    uint32_t raw_asset_index, load_base;
    uint32_t descriptor_address, body_slot_address, secondary_slot_address;
    uint32_t source_pc, read_address;
    unsigned completed_reads;
    /* offset, sector and sectors become valid after 1, 2 and 3 reads. Use the
     * disk load plan only when status is COMPLETE. */
    uint32_t descriptor_offset, sector, sectors;
    KiPaletteAssetPublication last_publication;
    uint32_t publication_pc, publication_address, publication_value;
} KiPaletteAssetLoadResult;

/* 0x8800d82c up to 0x8800d86c: plan the disk load of a palette asset. Reads
 * descriptor+8, stores the secondary slot, reads descriptor+0 and +4, and
 * stores the body slot in the delay slot of the J to 0x8802d940. Index and
 * T0 arithmetic wrap at 32 bits; the index is not clamped, and a read the
 * data does not cover simply fails. NULL slots is BAD_CONTEXT with no reads.
 * A NULL or false read stops at that LW and keeps earlier slot stores;
 * restore before retrying. COMPLETE gives a load plan; no disk transfer
 * happens. Not yet called by the game. */
KiPaletteAssetLoadResult ki_palette_asset_load_projection(KiPaletteAssetLoadSlots *slots,
                                                          uint32_t raw_asset_index,
                                                          uint32_t load_base,
                                                          KiPaletteRead32 read32, void *context);

/* The scene root word at 0x8809013c, supplied by the caller. */
typedef struct {
    uint32_t scene_root_9013c;
} KiPaletteSceneRoot;

typedef struct {
    KiPaletteCommandStatus status;
    uint8_t stage; /* arcade 0x6238 */
    uint32_t table_address, selected_descriptor, actor_count;
    uint32_t source_pc, read_address;
    /* selected_descriptor and actor_count become valid after 1 and 2 reads. */
    unsigned completed_reads;
    bool published_root;
    uint32_t publication_pc, publication_address, publication_value;
} KiPaletteSceneResult;

/* 0x8800e774 up to 0x8800e7a8: set the scene root. raw_mode is the byte the
 * LBU at 0x8800e770 loads from 0x6238. The LW at 0x8800e784 reads the
 * descriptor from the table at 0x8800e848 + mode*4, then the LW at 0x8800e78c
 * reads descriptor+4 (the count). A count of 2 keeps the root; otherwise the
 * SW at 0x8800e7a4 sets it to 0x887F0000. The mode is not clamped.
 * NULL owner is BAD_CONTEXT with no reads. A NULL or false read stops at that
 * LW; an unaligned LW stops before calling the reader. A NULL context is fine
 * if the reader accepts it. Restore before retrying. COMPLETE means
 * 0x8800e7a8 was reached; nothing else is set up. Not yet called by the
 * game. */
KiPaletteSceneResult ki_palette_scene_root_projection(KiPaletteSceneRoot *owner,
                                                      uint8_t stage /* arcade 0x6238 */,
                                                      KiPaletteRead32 read32, void *context);

/* The pending scene load: three arcade words, all supplied by the caller. */
typedef struct {
    uint32_t next_sector;       /* arcade 0x7B28 */
    uint32_t next_destination;  /* arcade 0x7B2C */
    uint32_t remaining_sectors; /* arcade 0x7B30 */
} KiPalettePendingSceneLoad;

typedef enum {
    KI_PALETTE_PENDING_NONE,
    KI_PALETTE_PENDING_NO_PENDING,
    KI_PALETTE_PENDING_OUTBOUND_PLAN
} KiPalettePendingLoadRoute;

typedef struct {
    KiPaletteCommandStatus status;
    KiPalettePendingLoadRoute route;
    uint32_t requested_limit, source_pc;
    /* Valid only for OUTBOUND_PLAN: the register values passed to the loader. */
    uint32_t load_destination, sector, sectors;
} KiPalettePendingLoadResult;

/* 0x8800d764: take the next chunk of a pending scene load. NULL owner is
 * BAD_CONTEXT with no stores; otherwise it cannot stop. With nothing
 * remaining it returns NO_PENDING at the JR at 0x8800d7c0. Otherwise the
 * sign of the 32-bit SUBU of remaining minus the limit picks the chunk (not
 * an unsigned minimum); remaining is stored first, then the destination and
 * sector are read and advanced, the sector store sitting in the J's delay
 * slot. OUTBOUND_PLAN means the J to 0x8802d940 was reached; no disk I/O
 * happens. A zero or high-bit chunk is passed on unchanged. Not yet called
 * by the game. */
KiPalettePendingLoadResult
ki_palette_pending_scene_load_projection(KiPalettePendingSceneLoad *owner,
                                         uint32_t requested_limit);
typedef bool (*KiPaletteRead8)(void *context, uint32_t source_address, uint8_t *value);

/* Starting values, supplied by the caller. The 0x6238 word also holds the
 * bytes 0x623A/B; scene init changes only its low byte. */
typedef struct {
    uint32_t stage_word;   /* arcade 0x6238 */
    uint8_t variant;       /* arcade 0x4F3A */
    uint8_t metadata_byte; /* arcade 0x84E4 */
    KiPalettePendingSceneLoad pending;
} KiPaletteSceneInitState;

typedef enum {
    KI_PALETTE_SCENE_INIT_NONE,
    KI_PALETTE_SCENE_INIT_STAGE,
    KI_PALETTE_SCENE_INIT_VARIANT,
    KI_PALETTE_SCENE_INIT_BYTE,
    KI_PALETTE_SCENE_INIT_REMAINING,
    KI_PALETTE_SCENE_INIT_SECTOR,
    KI_PALETTE_SCENE_INIT_DESTINATION
} KiPaletteSceneInitPublication;

typedef struct {
    KiPaletteCommandStatus status;
    uint8_t incoming_stage; /* arcade 0x6238 */
    uint8_t metadata_byte;
    uint32_t descriptor_address, source_pc, read_address;
    /* Byte, count, sector and destination become valid after 1, 2, 3 and 4 reads. */
    unsigned completed_reads;
    uint32_t metadata_count, metadata_sector, metadata_destination;
    /* Valid only when COMPLETE, on the way to 0x8800d764; no load planned yet. */
    uint32_t requested_limit;
    KiPaletteSceneInitPublication last_publication;
    uint32_t publication_pc, publication_address, publication_value;
    unsigned publication_width;
} KiPaletteSceneInitResult;

/* 0x8800e188..e1f0: start loading a scene. The low byte of the mode word is
 * read once. Mode 20 stores 5 in that byte and sets the flag to 1, but still
 * uses metadata entry 20. Mode 5 clears the flag; other modes leave every
 * flag bit alone. Metadata is read in order: the byte at +0C, then the words
 * at +8, +4 and +0. Nothing pending is stored until all words are read;
 * then remaining, sector and destination are stored, the last in the J's
 * delay slot. COMPLETE reaches 0x8800d764 with a limit of 0xC350; no load
 * runs. NULL state is BAD_CONTEXT with no reads. A NULL or false read stops
 * at that load, after earlier stores. A NULL context is fine if the readers
 * accept it; readers must not change the state. Restore before retrying.
 * The mode is not clamped. Not yet called by the game. */
KiPaletteSceneInitResult ki_palette_scene_init_projection(KiPaletteSceneInitState *state,
                                                          KiPaletteRead8 read8,
                                                          KiPaletteRead32 read32, void *context);
#endif
