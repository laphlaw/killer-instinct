#ifndef KI2_PROJECTED_OBJECTS_H
#define KI2_PROJECTED_OBJECTS_H
#include "ki2_projected_stage.h"

typedef struct {
    uint8_t sequence[348];
    uint16_t additive[19][32];
    int32_t entrance[4][2];
    int32_t angle_threshold[90];
} Ki2ProjectedConstants;

typedef struct {
    uint32_t value[KI2_PROJECTED_OBJECTS][9];
    uint32_t random;
    uint8_t flags[256];
    unsigned count;
} Ki2ProjectedObjects;

int ki2_projected_constants_open(Ki2ProjectedConstants *, const uint8_t *, size_t);
/* First construction clears flags/RNG explicitly. Subsequent source loads
 * copy descriptors while retaining the global flags/RNG supplied by caller. */
void ki2_projected_objects_reset(Ki2ProjectedObjects *, const Ki2ProjectedAsset *);
/* One source1fec0 command preparation, and source1fdec prepass respectively. */
int ki2_projected_object_command_advance(Ki2ProjectedObjects *, const Ki2ProjectedAsset *,
                                         const Ki2ProjectedConstants *, unsigned command);
int ki2_projected_objects_advance(Ki2ProjectedObjects *, const Ki2ProjectedAsset *,
                                  const Ki2ProjectedConstants *, const Ki2ProjectedCamera *,
                                  unsigned active);
/* Pure rendering of the already advanced descriptor states. */
int ki2_projected_object_command_draw(uint16_t pixels[76800], const Ki2ProjectedObjects *,
                                      const Ki2ProjectedAsset *, const Ki2ProjectedConstants *,
                                      const Ki2ProjectedCamera *, const Ki2ProjectedBackdrop *,
                                      unsigned command);
#endif
