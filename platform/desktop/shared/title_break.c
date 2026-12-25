#include "title_break.h"

#include "core/render/layered_projection.h"
#include "core/render/projected_texture.h"
#include <assert.h>
#include <string.h>

/* The eight double-sided triangles at 8803b920 and their motion at 8803bec4.
 * Each triangle uses the center and two points on the captured screen edge.
 * The arcade places its rotation pivot away from the triangle's center. */
static const struct {
    int pivot_x, pivot_y;
    int velocity_x, velocity_y;
    int pitch_step, roll_step;
} shards[] = {
    {100, 40, 4, 0, -3, 2},   {50, 80, 4, 4, 4, -2},      {-50, 80, -3, 4, 0, 2},
    {-100, 40, -4, 2, 3, -5}, {-100, -40, -4, -2, -3, 2}, {-50, -80, -3, -4, 5, -2},
    {50, -80, 3, -4, 0, 4},   {100, -40, 4, -4, 3, -2},
};

static const int edge[][2] = {
    {320, 120}, {320, 0}, {160, 0}, {0, 0}, {0, 120}, {0, 240}, {160, 240}, {320, 240},
};

void ki_title_break_begin(KiTitleBreak *effect) {
    /* 88020ed8 copies the outgoing frame into a zero-padded texture. Move
     * bottom-up to expand the rows in place. */
    for (int y = 239; y >= 0; --y) {
        uint16_t *row = effect->texture + y * 512;
        memmove(row, effect->texture + y * 320, 320 * sizeof *row);
        memset(row + 320, 0, (512 - 320) * sizeof *row);
    }
    memset(effect->texture + 240 * 512, 0, (256 - 240) * 512 * sizeof(uint16_t));
    effect->frame = 0;
}

static float rotation_radians(int degrees) {
    /* 880213b8 wraps positive angles. Negative angles reach the trig as-is. */
    if (degrees >= 360) {
        degrees %= 360;
    }
    return ((float)degrees / 180.0f) * 0x1.921fb6p+1f;
}

void ki_title_break_draw(const KiTitleBreak *effect, uint16_t *pixels) {
    if (effect->frame == 0) {
        for (unsigned y = 0; y < 240; ++y) {
            memcpy(pixels + y * 320, effect->texture + y * 512, 320 * sizeof *pixels);
        }
        return;
    }
    if (effect->frame >= KI_TITLE_BREAK_FRAMES) {
        return;
    }

    /* 8802132c draws before advancing. 88021588 projects at 160/z with
     * Q16 rotation about Z and then X, with no Y rotation for these shards. */
    int tick = (int)effect->frame - 1;
    for (unsigned i = 0; i < sizeof shards / sizeof *shards; ++i) {
        float pitch = rotation_radians(tick * shards[i].pitch_step);
        float roll = rotation_radians(tick * shards[i].roll_step);
        int pitch_cos = (int)lrintf(65536.0f * ki_layered_source_cos(pitch));
        int pitch_sin = (int)lrintf(65536.0f * ki_layered_source_sin(pitch));
        int roll_cos = (int)lrintf(65536.0f * ki_layered_source_cos(roll));
        int roll_sin = (int)lrintf(65536.0f * ki_layered_source_sin(roll));
        int pivot_x = shards[i].pivot_x, pivot_y = shards[i].pivot_y;
        int origin_x = pivot_x + tick * shards[i].velocity_x;
        int origin_y = pivot_y + tick * shards[i].velocity_y;
        KiTexturedVertex vertices[] = {
            {.u = 160, .v = 120},
            {.u = edge[i][0], .v = edge[i][1]},
            {.u = edge[(i + 1) % 8][0], .v = edge[(i + 1) % 8][1]},
        };
        for (unsigned j = 0; j < 3; ++j) {
            KiTexturedVertex *vertex = &vertices[j];
            int x = vertex->u - 160 - pivot_x;
            int y = 120 - vertex->v - pivot_y;
            int rotated_x = (x * roll_cos - y * roll_sin) >> 16;
            int rotated_y = (x * roll_sin + y * roll_cos) >> 16;
            int depth = 170 + 4 * tick + ((rotated_y * pitch_sin) >> 16);
            vertex->x = 160 + (origin_x + rotated_x) * 160 / depth;
            vertex->y = 120 - (origin_y + ((rotated_y * pitch_cos) >> 16)) * 160 / depth;
        }
        KiTexturedVertex a = vertices[0], b = vertices[1], c = vertices[2];
        int winding = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (winding < 0) {
            ki_projected_texture_triangle(pixels, effect->texture, a, b, c, true, NULL);
        } else if (winding > 0) {
            ki_projected_texture_triangle(pixels, effect->texture, a, c, b, true, NULL);
        }
    }
}
