/* KI v1.5d 01238–012a4 reverses the retained Castle Rooftop axis on a crossover. */
#include "core/simulation/simulation.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check_crossover(int32_t prior_depth_gap, int32_t expected_x, int32_t expected_z) {
    KiSimulation simulation;
    ki_simulation_reset(&simulation);
    ki_simulation_castle_rooftop_reset(&simulation);
    KiFighter *p1 = &simulation.fighters[0];
    KiFighter *p2 = &simulation.fighters[1];

    p1->x_q8 = -1200;
    p2->x_q8 = 1200;
    p2->depth_q8 = prior_depth_gap;
    ki_simulation_project(&simulation);
    memcpy(simulation.prior_fighters, simulation.fighters, sizeof simulation.prior_fighters);
    simulation.prior_gap = 2400;
    simulation.axis_x = 190;
    simulation.axis_z = 172;
    simulation.separation_distance_q8 = 3329;
    const bool was_left = p1->screen_x_q16 < p2->screen_x_q16;

    p1->x_q8 = 1200;
    p2->x_q8 = -1200;
    ki_simulation_finalize(&simulation);

    assert(was_left != (p1->screen_x_q16 < p2->screen_x_q16));
    assert(simulation.axis_x == expected_x && simulation.axis_z == expected_z);
    assert(simulation.separation_distance_q8 == 3329);
}

int main(void) {
    /* Both cases cross the same screen-space side. Only the first has a
     * tick-start world distance strictly below the original 3000 threshold. */
    check_crossover(1799, -190, -172);
    check_crossover(1800, 190, 172);
    puts("STORM_CROSSOVER_AXIS_PASS");
}
