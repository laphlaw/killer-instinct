#include "ki2_scenery_contact.h"
#include <string.h>

static uint32_t word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put(uint8_t *p, uint32_t v) {
    for (unsigned j = 0; j < 4; ++j) {
        p[j] = (uint8_t)(v >> (8 * j));
    }
}

static int executing(const Ki2ReactionContactInput *i) {
    return i->executing && i->locked && i->reaction;
}

void ki2_reaction_contact_reset(Ki2ReactionContact *s, const Ki2ReactionContactInput in[2]) {
    memset(s, 0, sizeof *s);
    for (unsigned i = 0; i < 2; ++i) {
        s->received_hits[i] = in[i].received_hits;
        s->age[i] = in[i].age;
        s->reaction[i] = in[i].reaction;
    }
}

void ki2_reaction_contact_step(Ki2ReactionContact *s, const Ki2ReactionContactInput in[2]) {
    for (unsigned i = 0; i < 2; ++i) {
        unsigned hit = in[i].received_hits != s->received_hits[i];
        unsigned restarted = in[i].reaction != s->reaction[i] || in[i].age < s->age[i];
        if (!executing(&in[i]) || (!hit && restarted)) {
            s->value[i] = 0;
        }
        /* Original120ac/120b0 publishes constant2 after the hit-reaction setup.
         * A native guard has no reaction execution; non-hit recovery must not latch. */
        if (hit && executing(&in[i])) {
            s->value[i] = 2;
        }
        s->received_hits[i] = in[i].received_hits;
        s->age[i] = in[i].age;
        s->reaction[i] = in[i].reaction;
    }
}

static int valid(const Ki2ReactionContact *s, const Ki2ReactionContactInput in[2]) {
    for (unsigned i = 0; i < 2; ++i) {
        if (s->received_hits[i] != in[i].received_hits || s->age[i] != in[i].age ||
            s->reaction[i] != in[i].reaction) {
            return 0;
        }
        if (s->value[i] != 0 && s->value[i] != 2) {
            return 0;
        }
        if (s->value[i] && !executing(&in[i])) {
            return 0;
        }
    }
    return 1;
}

int ki2_reaction_contact_save(const Ki2ReactionContact *s, const Ki2ReactionContactInput in[2],
                              uint8_t out[32]) {
    if (!s || !in || !out || !valid(s, in)) {
        return 0;
    }
    for (unsigned i = 0; i < 2; ++i) {
        put(out + 16 * i, s->received_hits[i]);
        put(out + 16 * i + 4, s->age[i]);
        put(out + 16 * i + 8, s->reaction[i]);
        put(out + 16 * i + 12, s->value[i]);
    }
    return 1;
}

int ki2_reaction_contact_load(Ki2ReactionContact *s, const Ki2ReactionContactInput in[2],
                              const uint8_t b[32]) {
    if (!s || !in || !b) {
        return 0;
    }
    Ki2ReactionContact next = {0};
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t v = word(b + 16 * i + 12);
        if (v != 0 && v != 2) {
            return 0;
        }
        next.received_hits[i] = word(b + 16 * i);
        next.age[i] = word(b + 16 * i + 4);
        next.reaction[i] = word(b + 16 * i + 8);
        next.value[i] = (uint8_t)v;
    }
    if (!valid(&next, in)) {
        return 0;
    }
    *s = next;
    return 1;
}
