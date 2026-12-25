/* Actual host long64 lrintf+narrowing against the N64 compatibility function. */
#include "platform/n64/src/runtime/math_compat.h"
#include <assert.h>
#include <fenv.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma STDC FENV_ACCESS ON
_Static_assert(sizeof(long) == 8 && sizeof(int) == 4, "Oracle requires current Mac widths");
_Static_assert(FLT_RADIX == 2 && FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128, "binary32 required");
static const int modes[] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
static unsigned checks;

static float from_bits(uint32_t bits) {
    float value;
    memcpy(&value, &bits, 4);
    return value;
}

/* Unsupported-input subprocesses must terminate, without invoking OS crash UI. */
_Noreturn void abort(void) {
    _Exit(91);
}

static void same(float value) {
    volatile float input = value;
    feclearexcept(FE_ALL_EXCEPT);
    int32_t expected = (int32_t)lrintf(input);
    int expected_flags = fetestexcept(FE_ALL_EXCEPT);
    feclearexcept(FE_ALL_EXCEPT);
    long actual = ki_n64_lrintf(input);
    int actual_flags = fetestexcept(FE_ALL_EXCEPT);
    if (actual != expected || actual_flags != expected_flags) {
        uint32_t bits;
        memcpy(&bits, &value, 4);
        fprintf(
            stderr,
            "MATH_MISMATCH bits=%08x mode=%d actual=%ld expected=%d flags=%d expected_flags=%d\n",
            bits, fegetround(), actual, expected, actual_flags, expected_flags);
        _Exit(1);
    }
    ++checks;
}

int main(int argc, char **argv) {
    if (argc == 3) {
        unsigned mode = (unsigned)strtoul(argv[2], NULL, 10);
        assert(mode < 4);
        assert(fesetround(modes[mode]) == 0);
        ki_n64_lrintf(from_bits((uint32_t)strtoul(argv[1], NULL, 16)));
        return 92;
    }
    assert(argc == 1);
    const uint32_t anchors[] = {0,          0x80000000, 1,          0x80000001, 0x3effffff,
                                0x3f000000, 0x3f000001, 0x3fc00000, 0x40200000, 0xbf000000,
                                0xbfc00000, 0xc0200000, 0x4b000000, 0xcb000000, 0x4effffff,
                                0x4f000000, 0x4f000001, 0xceffffff, 0xcf000000, 0xcf000001,
                                0x4f7fffff, 0x4f800000, 0x4f800001, 0xcf7fffff, 0xcf800000,
                                0xcf800001, 0x5effffff, 0xdeffffff, 0xdf000000, 0xd34212e8};
    for (unsigned mode = 0; mode < 4; ++mode) {
        assert(fesetround(modes[mode]) == 0);
        for (unsigned i = 0; i < sizeof anchors / sizeof *anchors; ++i) {
            same(from_bits(anchors[i]));
        }
        for (int i = -64; i <= 64; ++i) {
            for (int q = 0; q < 4; ++q) {
                same((float)i + (float)q * .25f);
            }
        }
        // Neighbors of powers-of-two cover binary32 exponent/long32 narrowing
        // boundaries without generating invalid int64 reference inputs.
        for (unsigned exponent = 1; exponent <= 62; ++exponent) {
            for (int sign = -1; sign <= 1; sign += 2) {
                float value = ldexpf((float)sign, (int)exponent);
                same(nextafterf(value, -INFINITY));
                same(value);
                same(nextafterf(value, INFINITY));
            }
        }
        assert(fegetround() == modes[mode]);
    }
    printf("MATH_COMPLETE passed=1 cases=%u rounding_modes=4 observed_bits=d34212e8\n", checks);
}
