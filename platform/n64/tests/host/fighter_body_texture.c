#include "platform/n64/src/render/fighters/fighter_body_texture.h"
#include <assert.h>
#include <string.h>
#include "platform/n64/src/arenas/coliseum/coliseum_body_edges.h"

static KiN64BodyTexture texture;
static uint16_t frame[240 * 320], reference[240 * 320];

int main(void) {
    /* Adjacent runs cancel one edge and preblend the other. The one-pixel
     * gap then blends two fractional edges onto the same background. */
    const uint8_t runs[] = {0, 0, 0,    0, 0, 0, 0,    0, 13, 0x20, 0,
                            1, 2, 0x16, 0, 1, 4, 0x34, 1, 1,  6};
    const uint16_t palette[128] = {0, 0x7c00, 0x03e0, 0x001f};
    for (int facing = -1; facing <= 1; facing += 2) {
        memset(frame, 0x5a, sizeof frame);
        assert(ki_n64_body_texture_plan_raw(&texture, runs, sizeof runs, palette, 4, 1));
        assert(texture.patch_count == 4 && !texture.patches[0].coverage0);
        ki_n64_body_texture_patch(&texture, frame, 160, 40, facing);
        unsigned first = ki_fighter_body_blend(palette[2], palette[1], 3);
        unsigned gap = ki_fighter_body_blend(palette[2], ki_body_bgr(0x5a5a), 1);
        assert(frame[40 * 320 + 160] == ki_body_rgba(first));
        assert(frame[40 * 320 + 160 + facing] == 0x5a5a);
        assert(frame[40 * 320 + 160 + 2 * facing] ==
               ki_body_rgba(ki_fighter_body_blend(palette[3], gap, 2)));
        memcpy(reference, frame, sizeof frame);
        memset(frame, 0x5a, sizeof frame);
        assert(coliseum_body_plan_edges(&texture, runs, sizeof runs, palette, 4, 1));
        coliseum_body_draw_edges(&texture, frame, 160, 40, facing);
        assert(!memcmp(reference, frame, sizeof frame));
    }

    /* Largest source row and farthest right edge, each within the CI8 area. */
    uint8_t tall[8 + 5 + 511] = {0, 0, 0, 0, 0, 0, 0, 0, 5, 0x30, 0, 1, 2};
    memset(tall + 13, 1, 511);
    assert(ki_n64_body_texture_plan_raw(&texture, tall, sizeof tall, palette, 1, 512));
    assert(texture.patch_count == 1 && texture.patches[0].row == 511);
    const uint8_t wide[] = {0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 255, 1, 4, 0x30, 63, 1, 2};
    assert(ki_n64_body_texture_plan_raw(&texture, wide, sizeof wide, palette, 320, 1));
    assert(texture.patch_count == 1 && texture.patches[0].col == 321);
    return 0;
}
