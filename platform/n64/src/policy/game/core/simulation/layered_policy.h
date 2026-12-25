#pragma once

/* Replaces core/simulation/layered_policy.h. */
#include "platform/n64/src/arenas/coliseum/coliseum_camera_terms.h"
#include "platform/n64/src/arenas/coliseum/coliseum_planar_mesh.h"

#define planar_mesh_tick(simulation, x, air)                                                       \
    ((simulation)->stage == KI1_STAGE_COLISEUM &&                                                  \
     ki_n64_coliseum_planar_mesh(&(simulation)->stage_mesh, (x), (air)))
