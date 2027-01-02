#pragma once
#include "../bout-clock/session_driver.h"

/* Count submissions, including repeated pictures, in the normal display
 * loop. One line at each boundary keeps logging off the critical path. */
static void castle_present(unsigned vi, unsigned cpu, unsigned prepare, unsigned acquire,
                           unsigned draw, unsigned sprites, unsigned hud) {
    static unsigned first, previous, last_tick, shown, max_gap, errors;
    static unsigned cpu_us, prepare_us, acquire_us, draw_us, sprite_us, hud_us;
    if (last_tick >= BOUT_TICKS) {
        return;
    }
    if (!shown) {
        first = previous = vi;
    }
    unsigned gap = vi - previous;
    if (gap > max_gap) {
        max_gap = gap;
    }
    previous = vi;
    ++shown;
    cpu_us += cpu;
    prepare_us += prepare;
    acquire_us += acquire;
    draw_us += draw;
    sprite_us += sprites;
    hud_us += hud;
    errors |= game.combat.players[0].error | game.combat.players[1].error | game.effects.errors;
    unsigned tick = simulation->tick;
    if ((last_tick < KI_SESSION_CPU_START && tick >= KI_SESSION_CPU_START) || tick >= BOUT_TICKS) {
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        debugf("CASTLE_PACE tick=%u vi=%u first=%u shown=%u max_gap=%u cpu=%u prep=%u acq=%u "
               "draw=%u sprites=%u hud=%u err=%u rng=%lx heap=%d\n",
               tick, vi, first, shown, max_gap, cpu_us, prepare_us, acquire_us, draw_us, sprite_us,
               hud_us, errors, (unsigned long)original_cpu.rng_state, heap.free);
    }
    last_tick = tick;
}
