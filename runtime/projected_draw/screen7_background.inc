/* N64 builds use platform/n64/src/policy/game/runtime/projected_draw/screen7_background.inc. */
int ki_projected_screen7_feedback_background(uint16_t pixels[76800],
                                             const KiProjectedScreen7Asset *a,
                                             const KiProjectedScreen7 *s, unsigned frame,
                                             unsigned installed, const uint32_t *feedback,
                                             unsigned feedback_installed) {
    if (!pixels || !a || !a->source || !s ||
        a->source->original_stage != KI1_STAGE_CHICAGO_ROOFTOP || frame >= 18 || installed > 1) {
        return 0;
    }
    uint32_t address, monitor = 0;
    if (installed && (!word(a->source, BASE + 0xa040 + frame * 4, &address) ||
                      !screen8_image(a->source, address, 50, 34, &monitor))) {
        return 0;
    }
    const int top[2] = {-15, 59}, height[2] = {74, 242};
    const unsigned offset[2] = {0, 142672};
    int first = top[0] + s->vertical_shift;
    if (first > 0) {
        memset(pixels, 0, (first >= 240 ? 239u : (unsigned)first) * 640);
    }
    for (unsigned i = 0; i < 2; ++i) {
        int start = top[i] + s->vertical_shift, pan = s->pan[i] % 960;
        if (pan < 0) {
            pan += 960;
        }
        for (int y = start < 0 ? 0 : start; y < 240 && y < start + height[i]; ++y) {
            const uint8_t *row =
                a->source->bundle + a->background + offset[i] + (size_t)(y - start) * 964 * 2;
            for (unsigned x = 0; x < 320; ++x) {
                unsigned column = ((unsigned)pan + x) % 960;
                /*161ec targets the raw panorama header base, while background
                 * sampling starts8bytes later: x199 becomes pixel195. */
                unsigned source_y = offset[i] / (964 * 2) + (unsigned)(y - start);
                const uint8_t *sample = row + column * 2;
                if (installed && source_y >= 105 && source_y < 139 && column >= 195 &&
                    column < 245) {
                    sample =
                        a->source->bundle + monitor + ((source_y - 105) * 50 + column - 195) * 2;
                }
                pixels[y * 320 + x] = (uint16_t)(sample[0] | (unsigned)sample[1] << 8);
                /*1613c also writes relative to the raw header:587 ->583. */
                if (feedback_installed && feedback && source_y >= 90 && source_y < 129 &&
                    column >= 583 && column < 641) {
                    unsigned at = (source_y - 90) * 58 + column - 583;
                    pixels[y * 320 + x] = (uint16_t)(feedback[at / 2] >> ((at & 1) * 16));
                }
            }
        }
    }
    int solid = 301 + s->vertical_shift;
    if (solid < 0) {
        solid = 0;
    }
    for (int y = solid; y < 240; ++y) {
        memset(pixels + y * 320, 0, 640);
    }
    return 1;
}
