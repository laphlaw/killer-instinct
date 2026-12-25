#pragma once

/* Equivalent code paths that a platform selects for speed. N64 builds use
 * platform/n64/src/policy/common/core/platform_policy.h instead. */

/* A mesh spring computes its force once for both nodes. */
#define KI_REUSE_SPRING_FORCE 0
/* Shaded spans check the palette bounds once where they can. */
#define KI_FAST_PALETTE_SPANS 0
/* Textured spans step both coordinates in one 64-bit word. */
#define KI_FAST_TEXTURE_SPANS 0
/* The CPU player copies only the coordinates the axis code reads. */
#define KI_COPY_AXIS_COORDINATES 0
/* Fighter select draws whole words and unclipped poses. Needs a big-endian CPU. */
#define KI_FAST_SELECTION 0
