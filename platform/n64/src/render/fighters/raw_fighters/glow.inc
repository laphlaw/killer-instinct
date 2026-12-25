/* Glow budget and counters. Private section of raw_fighters.c. */

/*258 private display-only upper bound. Original setting is ON. No actor/core edits. */
static unsigned glow_on = 1, glow_eligible, glow_drawn, glow_skipped, glow_body;

void ki_n64_glow_mode(unsigned on) {
    glow_on = !!on;
    glow_eligible = glow_drawn = glow_skipped = glow_body = 0;
}

static unsigned glow_allow(const KiEffect *e) {
    if (e->character != KI_CHARACTER_GLACIUS || e->type != 18 || e->glow != 99) {
        return 1;
    }
    ++glow_eligible;
    if (glow_on) {
        ++glow_drawn;
        return 1;
    }
    ++glow_skipped;
    return 0;
}

void ki_n64_glow_report(unsigned pass, unsigned which) {
    debugf("GLOW_FIGHT pass=%u case=%u on=%u eligible=%u drawn=%u skipped=%u ordinary_body=%u\n",
           pass, which, glow_on, glow_eligible, glow_drawn, glow_skipped, glow_body);
}

void ki_n64_glow_stats(unsigned out[5]) {
    out[0] = glow_on;
    out[1] = glow_eligible;
    out[2] = glow_drawn;
    out[3] = glow_skipped;
    out[4] = glow_body;
}
