/* Resample only the source positions. Keep the run-edge blend commands for
 * the live framebuffer. Integer translations all share the same DDA phase. */
#define KI_BREAKER_PULSE_SCALE 3584
static uint8_t breaker_pulse_rows[1620];
static bool breaker_pulse_ready;

static void breaker_store16(uint8_t *p, int value) {
    p[0] = value;
    p[1] = (uint16_t)value >> 8;
}

static bool breaker_prepare_shrink(const uint8_t *raw, unsigned bytes) {
    enum { SCALE = KI_BREAKER_PULSE_SCALE, ONE = 4096 };

    if (bytes < 8) {
        return false;
    }
    const int xq = 2048 - (int16_t)ki_fx_le16(raw) * SCALE;
    const int yq = 2048 + (int16_t)ki_fx_le16(raw + 2) * SCALE;
    const unsigned width = ki_fx_le16(raw + 4);
    const unsigned rows = ki_fx_le16(raw + 6) * SCALE >> 12;
    const unsigned phase_x = xq & 4095;
    const uint8_t *next = raw + 8, *begin = next, *end = next, *limit = raw + bytes;
    uint8_t *dst = breaker_pulse_rows + 8;
    uint8_t *const capacity = breaker_pulse_rows + sizeof breaker_pulse_rows;
    unsigned phase_y = (yq & 4095) ^ 4095;
    breaker_store16(breaker_pulse_rows, -(xq >> 12));
    breaker_store16(breaker_pulse_rows + 2, yq >> 12);
    breaker_store16(breaker_pulse_rows + 4, (phase_x + width * SCALE) >> 12);
    breaker_store16(breaker_pulse_rows + 6, rows);
    for (unsigned row = 0; row < rows; ++row) {
        do {
            if (next >= limit || !*next || *next > limit - next) {
                return false;
            }
            begin = next + 1;
            end = next + *next;
            next = end;
            phase_y += SCALE;
        } while (phase_y < ONE);
        phase_y -= ONE;
        if (dst == capacity) {
            return false;
        }
        uint8_t *const row_size = dst++;
        unsigned phase = phase_x, skip = 0, consumed = 0;
        const uint8_t *p = begin;
        while (p < end) {
            if (end - p < 3) {
                return false;
            }
            const unsigned flags = p[0], gap = p[1], count = p[2];
            p += 3;
            consumed += gap + count;
            /* p never passes end, so the difference is not negative. */
            if (consumed > width || count > (unsigned)(end - p)) {
                return false;
            }
            phase += gap * SCALE;
            skip += phase >> 12;
            phase &= 4095;
            uint8_t *const run = dst;
            if (capacity - dst < 3 + (int)count || skip > 255) {
                return false;
            }
            dst += 3;
            for (unsigned i = 0; i < count; ++i) {
                phase += SCALE;
                if (phase >= ONE) {
                    phase -= ONE;
                    *dst++ = p[i];
                }
            }
            if (dst == run + 3) {
                dst = run;
            } else {
                run[0] = flags;
                run[1] = skip;
                run[2] = dst - run - 3;
                skip = 0;
            }
            p += count;
        }
        if (dst - row_size > 255) {
            return false;
        }
        *row_size = dst - row_size;
    }
    return true;
}
