#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* N64 core-only lrintf replacement: reproduce the existing Mac long64 round
 * followed immediately by signed32 narrowing. The return type preserves the
 * math.h lrintf declaration when the core uses -Dlrintf=ki_n64_lrintf.
 * Supported input is finite [-2^63,2^63); other inputs stop explicitly. */
long ki_n64_lrintf(float value);
#ifdef __cplusplus
}
#endif
