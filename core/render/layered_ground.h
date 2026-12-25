/* Canyon's ground: a chain of spring nodes that the floor height is sampled
 * from. */

#ifndef KI_LAYERED_GROUND_H
#define KI_LAYERED_GROUND_H
#include <stdint.h>
#include <assert.h>
#include <math.h>
#include "core/simulation/stage_world.h"

/* 08680..08748 (stage 5, mode 0). Reset sets up 50 nodes: five fixed
 * anchors, 40 moving nodes, five fixed anchors. Physics uses only 42; the
 * ground lookup can read anchors 2..48. The division remainder is kept even
 * when the quotient is clamped, as the arcade does. Field 1 is the current Y
 * (motion and shadow); field 11 is the rest Y (actor +A0). Compile with
 * -ffp-contract=off and the default round-to-nearest. */
enum { KI_CANYON_GROUND_NODES = 50 };

static inline int32_t
ki_canyon_ground_sample(int32_t x, const float node[KI_CANYON_GROUND_NODES][12], unsigned field) {
    assert(field == 1 || field == 11);
    int32_t delta = (int32_t)((uint32_t)x - 0xfffd95b4u);
    int32_t index = delta / 0x193c, remainder = delta % 0x193c;
    if (index < 2) {
        index = 2;
    }
    if (index >= 48) {
        index = 47;
    }
    float a = node[index][field] - 3.0f, b = node[index + 1][field] - 3.0f;
    a = a * 65536.0f;
    b = b * 65536.0f;
    int32_t first = (int32_t)lrintf(a), second = (int32_t)lrintf(b);
    int32_t difference = (int32_t)((uint32_t)second - (uint32_t)first);
    int32_t product = (int32_t)((uint32_t)remainder * (uint32_t)difference);
    return (int32_t)((uint32_t)first + (uint32_t)(product / 0x193c));
}

static inline void ki_canyon_ground_contact(int32_t x, float node[KI_CANYON_GROUND_NODES][12]) {
    /* 040f4–04174 uses an X origin distinct from the floor sampler's. */
    int32_t delta = (int32_t)((uint32_t)x - UINT32_C(0xfffd89b4));
    int32_t index = delta / 0x193c;
    if (index < 2) {
        index = 2;
    }
    if (index >= 48) {
        index = 47;
    }
    node[index][10] = 0.2f;
    node[index + 1][10] = 0.1f;
    node[index - 1][10] = 0.1f;
}

static inline void ki_canyon_world_tick(int32_t *x, int32_t *opponent_x, int32_t *ground,
                                        uint8_t *boundary_hold, unsigned flags, int32_t separation,
                                        const float node[KI_CANYON_GROUND_NODES][12]) {
    int32_t sample = ki_canyon_ground_sample(*x, node, 11);
    /* 087bc: an arithmetic quarter, before the world clamp. */
    int32_t quarter = sample >= 0 ? sample / 4 : -(int32_t)((-(int64_t)sample + 3) / 4);
    ki_coliseum_world_tick(x, opponent_x, ground, boundary_hold, flags, separation);
    *ground = sample - quarter;
}
#endif
