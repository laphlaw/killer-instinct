/* The axis turn of a strong launch on the projected stages. */

#ifndef KI_PROJECTED_AXIS_H
#define KI_PROJECTED_AXIS_H
#include <stdint.h>

/* KI1 A164..A244 and KI2 12124..12208: turn the axis for a strong launch. */
static inline void ki_projected_turn_axis(const uint8_t table[64], unsigned angle, int32_t *x,
                                          int32_t *z) {
    int32_t co = table[angle & 63], sn = table[(angle & 63) ^ 63];
    if (angle >= 192) {
        int32_t old = co;
        co = sn;
        sn = -old;
    } else if (angle >= 128) {
        co = -co;
        sn = -sn;
    } else if (angle >= 64) {
        int32_t old = co;
        co = -sn;
        sn = old;
    }
    int32_t ax = (*x * co + *z * sn) >> 8, az = (*z * co - *x * sn) >> 8;
    *x = ax;
    *z = az;
}
#endif
