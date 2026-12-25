#pragma once

/* A quality of four is the original 320 × 240 artwork raster. */
extern unsigned ki_n64_canyon_quality;

static inline int ki_canyon_scaled_ceil(int value, unsigned quality) {
    return (value * (int)quality + 3) >> 2;
}
