#pragma once

static inline unsigned castle_edge(unsigned weight, unsigned setup) {
    return weight ? setup + (weight == 2 ? 5 : 7) : 0;
}

/* 10DC4 / 11094, unrolled full-scale groups of up to 32 pixels. */
static inline unsigned ki_sprite_run_cost(unsigned n, unsigned a, unsigned b, int more) {
    return 26 + 3 * n + 6 * ((n - 1) / 32) + (n % 32 ? (n > 32 ? 2 : 3) : 0) +
           castle_edge(a, 8) + castle_edge(b, 5) + 2 * more;
}
