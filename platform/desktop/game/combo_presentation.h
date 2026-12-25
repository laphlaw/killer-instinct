#pragma once
#include <stdbool.h>

/* Enhanced host presentation only. Never change the original queue/count. */
typedef enum {
    KI_COMBO_TRIPLE,
    KI_COMBO_SUPER,
    KI_COMBO_HYPER,
    KI_COMBO_BRUTAL,
    KI_COMBO_MASTER,
    KI_COMBO_AWESOME,
    KI_COMBO_BLASTER,
    KI_COMBO_MONSTER,
    KI_COMBO_KING,
    KI_COMBO_KILLER,
    KI_COMBO_CRAZY,
    KI_COMBO_GODLIKE,
    KI_COMBO_ULTRA,
    KI_COMBO_ULTIMATE,
    KI_COMBO_BREAKER,
    KI_COMBO_NONE
} KiComboRating;

static inline const char *ki_combo_cue(KiComboRating rating) {
    static const char *const cues[] = {
        "voice.announcer.triple",  "voice.announcer.super",    "voice.announcer.hyper",
        "voice.announcer.brutal",  "voice.announcer.master",   "voice.announcer.awesome",
        "voice.announcer.blaster", "voice.announcer.monster",  "voice.announcer.king",
        "voice.announcer.killer",  "voice.announcer.crazy",    "voice.announcer.godlike",
        "voice.announcer.ultra",   "voice.announcer.ultimate", "voice.announcer.combo-breaker"};
    return rating < KI_COMBO_NONE ? cues[rating] : (const char *)0;
}

static inline KiComboRating ki_combo_rating(unsigned count, bool ultra) {
    if (count == 99) {
        return KI_COMBO_BREAKER;
    }
    if (count < 3) {
        return KI_COMBO_NONE;
    }
    if (ultra) {
        return KI_COMBO_ULTRA;
    }
    if (count >= 100) {
        return KI_COMBO_ULTIMATE;
    }
    if (count >= 30) {
        return KI_COMBO_GODLIKE;
    }
    if (count >= 18) {
        return KI_COMBO_CRAZY;
    }
    if (count >= 12) {
        return KI_COMBO_KILLER;
    }
    return (KiComboRating)(count - 3);
}
