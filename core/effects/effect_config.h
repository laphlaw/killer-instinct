/* The two configuration bytes at arcade 0xDC20/DC21 that the effect code reads,
 * and the arcade routine that fills them from the DIP switches. */

#ifndef KI_EFFECT_CONFIG_H
#define KI_EFFECT_CONFIG_H
#include <stdbool.h>
#include <stdint.h>

/* Arcade bytes 0xDC20 and 0xDC21, shared by the effect code. The caller fills
 * them; nothing here picks a default. */
typedef struct {
    uint8_t dc20, dc21;
} KiEffectConfig;

typedef struct {
    /* The arcade reads the DIP switches at 0xB00000A0 twice, at 0x8800039c and
     * 0x880003b4. source_pc says which; read the switches again each time. */
    bool (*read_dsw_byte)(void *, uint32_t source_pc, uint8_t *);
    bool (*read_word_6208)(void *, uint32_t *); /* meaning unknown */
    void *context;
} KiEffectConfigBorrow;

typedef enum {
    KI_EFFECT_CONFIG_BAD_CONTEXT,
    KI_EFFECT_CONFIG_COMPLETE,
    KI_EFFECT_CONFIG_MISSING_READ
} KiEffectConfigStatus;

typedef struct {
    KiEffectConfigStatus status;
    uint32_t source_pc, read_address;
    /* Valid only on COMPLETE: the word loaded into A2 at 0x880003bc. For
     * diagnostics only; never saved. */
    uint32_t word_6208; /* meaning unknown */
} KiEffectConfigResult;

/* 0x88000398..003cc: fill the configuration. 0xDC20 is stored after the
 * first DIP switch read; the second read and the read of 0x6208 come before
 * 0xDC21 is stored. A NULL or false read stops there and keeps earlier
 * stores. A NULL config is BAD_CONTEXT. A NULL context is fine if the
 * readers accept it. Readers must not change config, though a recorded input
 * stream may advance. Restore config and the input stream before retrying.
 * Values are stored as read. The later 0x625E work is not included. Not yet
 * called by the game. */
KiEffectConfigResult ki_effect_config_sample_checked(KiEffectConfig *,
                                                     const KiEffectConfigBorrow *);
#endif
