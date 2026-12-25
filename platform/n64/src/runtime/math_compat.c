#include "math_compat.h"
#include "platform/n64/n64_error.h"
#include <math.h>
#include <float.h>
#include <fenv.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef N64
#include <libdragon.h>
#else
#include <stdio.h>
#endif
#ifndef KI_N64_ROUND_HW
#define KI_N64_ROUND_HW 0
#endif
_Static_assert(FLT_RADIX == 2 && FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128 && sizeof(float) == 4,
               "N64 math compatibility requires IEEE binary32");

long ki_n64_lrintf(float value) {
    /* At this magnitude every representable binary32 value is integral, so
     * the exclusive upper bound also excludes every rounding-to-int64 overflow
     * in all rounding modes. -2^63 itself remains a valid rounded value. */
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    uint32_t magnitude = bits & UINT32_C(0x7fffffff);
    if (magnitude > UINT32_C(0x5f000000) || (magnitude == UINT32_C(0x5f000000) && !(bits >> 31))) {
#ifdef N64
        ki_n64_fatal("Unsupported N64 lrintf input bits=%08lx", (unsigned long)bits);
#else
        fprintf(stderr, "Unsupported N64 lrintf input bits=%08lx\n", (unsigned long)bits);
#endif
        abort();
    }
    uint32_t low;
    unsigned exponent = magnitude >> 23;
    if (exponent >= 150) {
        /* Binary32 has no fractional bits at |x|>=2^23. Decode its exact integer
         * directly: R4300 conversions can reject values well inside int64 and
         * a 32-bit long would overflow. Shifts>=32 have zero low32 bits. */
        unsigned shift = exponent - 150;
        low = shift >= 32 ? 0 : ((magnitude & UINT32_C(0x7fffff)) | UINT32_C(0x800000)) << shift;
        if (bits >> 31) {
            low = 0 - low;
        }
    } else if (exponent == 0) {
        /* R4300 conversion also rejects subnormals. Their magnitudes are below
         * half: only directed rounding away from zero produces a unit result. */
        low = 0;
        if (magnitude) {
            int mode = fegetround();
            if (mode == FE_UPWARD && !(bits >> 31)) {
                low = 1;
            }
            if (mode == FE_DOWNWARD && (bits >> 31)) {
                low = UINT32_MAX;
            }
            feraiseexcept(FE_INEXACT);
        }
    } else {
        /* Small normal inputs are inside even the signed32 conversion range.
         * libc preserves the active mode and inexact flag for fractional input. */
#if defined(N64) && KI_N64_ROUND_HW
        /* Here value is normal and |value|<2^23: signed32 conversion is safe.
         * cvt.w.s honors FCSR rounding and retains sticky exception flags.
         * Larger integral/subnormal/nonfinite cases keep their original path. */
        float word;
        __asm__ volatile("cvt.w.s %0,%2\n\tmfc1 %1,%0" : "=&f"(word), "=r"(low) : "f"(value));
#else
        low = (uint32_t)(uint64_t)llrintf(value);
#endif
    }
    /* Map low32 explicitly, without an out-of-range signed C conversion. */
    int32_t narrowed = low <= INT32_MAX ? (int32_t)low : -1 - (int32_t)(UINT32_MAX - low);
    return (long)narrowed;
}
