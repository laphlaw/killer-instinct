#pragma once
#include <stddef.h>
#include <stdint.h>

/* KI1 host inputs for the witnessed KI2 reaction class2 route. This does not
 * translate KI1 attack-class/hurt-selector numbers or supply KI2 VM class1. */
typedef struct {
    uint32_t received_hits, age, reaction;
    unsigned executing, locked;
} Ki2ReactionContactInput;

typedef struct {
    uint32_t received_hits[2], age[2], reaction[2];
    uint8_t value[2];
} Ki2ReactionContact;

enum { KI2_REACTION_CONTACT_BYTES = 32 };

void ki2_reaction_contact_reset(Ki2ReactionContact *, const Ki2ReactionContactInput[2]);
void ki2_reaction_contact_step(Ki2ReactionContact *, const Ki2ReactionContactInput[2]);
int ki2_reaction_contact_save(const Ki2ReactionContact *, const Ki2ReactionContactInput[2],
                              uint8_t[32]);
int ki2_reaction_contact_load(Ki2ReactionContact *, const Ki2ReactionContactInput[2],
                              const uint8_t[32]);
