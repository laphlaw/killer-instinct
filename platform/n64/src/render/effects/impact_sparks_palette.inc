/* The RDP's additive blend wraps on overflow. Approximate the arcade's
 * saturated addition with source-over using one neutral background estimate. */
static void spark_make_palette_texture(unsigned palette) {
    uint32_t colors[32];
    unsigned weights[32] = {0};
    for (unsigned i = 0; i < 32; ++i) {
        const unsigned color = particle_palette[palette][16 + i];
        unsigned rgb[3] = {color & 31, (color >> 5) & 31, (color >> 10) & 31};
        unsigned peak = rgb[0] > rgb[1] ? rgb[0] : rgb[1];
        if (rgb[2] > peak) {
            peak = rgb[2];
        }

        enum { BACKGROUND = 96, ALPHA_DIVISOR = 31 * (255 - BACKGROUND) };

        unsigned alpha = (peak * 255u * 255u + ALPHA_DIVISOR / 2) / ALPHA_DIVISOR;
        if (alpha > 255) {
            alpha = 255;
        }
        for (unsigned channel = 0; channel < 3; ++channel) {
            const unsigned value =
                alpha ? BACKGROUND + (rgb[channel] * 255u * 255u) / (31u * alpha) : 0;
            rgb[channel] = value > 255 ? 255 : value;
        }
        colors[i] = (rgb[0] << 24) | (rgb[1] << 16) | (rgb[2] << 8) | alpha;
    }

    uint32_t *art = spark_texture.buffer;
    unsigned edges[4] = {SPARK_TEXTURE_EDGE, SPARK_TEXTURE_EDGE, 0, 0};
    for (unsigned y = 0; y < SPARK_TEXTURE_EDGE; ++y) {
        for (unsigned x = 0; x < SPARK_TEXTURE_EDGE; ++x) {
            unsigned sx = (2 * x + 1) * SPARK_SOURCE_WIDTH / (2 * SPARK_TEXTURE_EDGE);
            unsigned sy = SPARK_SOURCE_HEIGHT - 1 -
                          (2 * y + 1) * SPARK_SOURCE_HEIGHT / (2 * SPARK_TEXTURE_EDGE);
            const unsigned index = projectile_impact.index[sy][sx];
            const uint32_t color = index == UINT8_MAX ? 0 : colors[index >> 1];
            art[y * SPARK_TEXTURE_EDGE + x] = color;
            if (index != UINT8_MAX) {
                ++weights[index >> 1];
            }
            if (color & 255) {
                if (x < edges[0]) {
                    edges[0] = x;
                }
                if (y < edges[1]) {
                    edges[1] = y;
                }
                if (x + 1 > edges[2]) {
                    edges[2] = x + 1;
                }
                if (y + 1 > edges[3]) {
                    edges[3] = y + 1;
                }
            }
        }
    }
    if (!edges[2]) {
        edges[0] = edges[1] = 0;
    }
    spark_build_axes(spark_axis_x, edges);
    unsigned initial_energy = 0;
    for (unsigned fade = 0; fade < SPARK_FADES; ++fade) {
        unsigned energy = 0;
        for (unsigned i = 0; i < 32; ++i) {
            const unsigned color = particle_palette[palette][16 + i - fade];
            energy += weights[i] * ((color & 31) + ((color >> 5) & 31) + ((color >> 10) & 31));
        }
        if (!fade) {
            initial_energy = energy;
        }
        const unsigned alpha = initial_energy ? 255 * energy / initial_energy : 0;
        spark_palette_alpha[fade] = alpha > 255 ? 255 : alpha;
    }
    data_cache_hit_writeback(art, KI_N64_SPARK_TEXTURE_BYTES);
    spark_atlas_palette = palette;
}
