#pragma once

#include "core/combat/combat.h"

enum { KI_BUG_FIX_DETAIL_LINES = 5 };

static const struct {
    const char *label;
    uint8_t flag;
    const char *details[KI_BUG_FIX_DETAIL_LINES];
} ki_bug_fix_entries[] = {
    {
        "TJ Ultra vs Riptor",
        KI_BUG_FIX_TJ_ULTRA_RIPTOR,
        {"TJ's Ultra can miss its last", "two hits against Riptor.",
         "This fix lets both hits connect."},
    },
    {
        "Thunder Juggle vs Jago",
        KI_BUG_FIX_THUNDER_JUGGLE_JAGO,
        {"Thunder's MP ender can miss", "its last hit against Jago.", "This fix lets it connect."},
    },
    {
        "Fulgore Eye Laser",
        KI_BUG_FIX_FULGORE_EYE_LASER,
        {"An early Eye Laser can drop", "the combo after Fulgore's HK.",
         "This fix buffers the input", "for up to six frames."},
    },
    {
        "Eyedol vs Fulgore",
        KI_BUG_FIX_EYEDOL_HEADBUTT,
        {"Eyedol's Headbutt can miss", "a standing Fulgore.", "This fix extends its reach",
         "by one unit in this matchup."},
    },
    {
        "Demo Fight Sounds",
        KI_BUG_FIX_DEMO_SOUNDS,
        {"The arcade mutes the fighters", "during demo matches.", "Turn this on to hear voices",
         "and hit sounds in demos."},
    },
};

enum { KI_BUG_FIX_COUNT = sizeof ki_bug_fix_entries / sizeof *ki_bug_fix_entries };
