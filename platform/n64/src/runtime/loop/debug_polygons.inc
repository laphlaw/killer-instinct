/* Collision shapes drawn over the fight for the Z+B shortcut. */

static void debug_line(surface_t *fb, int x0, int y0, int x1, int y1, uint16_t color) {
    uint16_t *pixels = UncachedAddr(fb->buffer);
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;
    for (;;) {
        if ((unsigned)x0 < fb->width && (unsigned)y0 < fb->height) {
            pixels[y0 * (fb->stride / 2) + x0] = color;
        }
        if (x0 == x1 && y0 == y1) {
            break;
        }
        int twice = 2 * error;
        if (twice >= dy) {
            error += dy;
            x0 += sx;
        }
        if (twice <= dx) {
            error += dx;
            y0 += sy;
        }
    }
}

static unsigned debug_polygons(surface_t *fb, const KiSimulation *sim) {
    KiDebugPolygon shapes[24];
    unsigned count = ki_combat_debug_state(&game.combat, sim, shapes, 24);
    if (count > 24) {
        count = 24;
    }
    for (unsigned i = 0; i < count; ++i) {
        const KiDebugPolygon *p = &shapes[i];
        if (p->count < 2 || p->count > 4) {
            continue;
        }
        uint16_t color = p->kind == KI_DEBUG_ATTACK ? 0xf801
                         : p->kind == KI_DEBUG_PUSH ? 0x003f
                                                    : 0x07c1;
        if (p->kind == KI_DEBUG_ATTACK && p->player < 2 &&
            game.combat.players[p->player].confirm_ticks) {
            color = 0xffc1;
        }
        if (!p->active) {
            color = 0x7bdf;
        }
        for (unsigned j = 0; j < p->count; ++j) {
            debug_line(fb, p->x[j], p->y[j], p->x[(j + 1) % p->count], p->y[(j + 1) % p->count],
                       color);
        }
    }
    graphics_set_color(graphics_make_color(255, 255, 0, 255), 0);
    if (game.combat.players[0].confirm_ticks) {
        graphics_draw_text(fb, 8, 8, "P1 HIT");
    }
    if (game.combat.players[1].confirm_ticks) {
        graphics_draw_text(fb, 256, 8, "P2 HIT");
    }
    return count;
}
