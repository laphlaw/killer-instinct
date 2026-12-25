#pragma once
#include "platform/n64/src/arenas/flat/flat_stage.h"
#include "platform/n64/src/arenas/coliseum/coliseum_adapter.h"
#include "platform/n64/src/arenas/projected/projected_adapter.h"
#include "platform/n64/src/arenas/sky_platform/sky_platform_adapter.h"
#include "platform/n64/src/arenas/castle_rooftop/castle_rooftop_adapter.h"
#include "fall_cache.h"
#include "platform/n64/src/arenas/chicago_rooftop/chicago_rooftop_adapter.h"
#include "platform/n64/src/arenas/chicago_rooftop/chicago_rooftop_display.h"

/* Platform renderer only. Simulation and stage lifecycle remain in KiGame. */
typedef struct {
    KiStage flat;
    KiColiseumAdapter coliseum;
    KiStageWorkspace *workspace;
    KiProjectedAdapter *projected;
    KiSkyPlatformAdapter *sky_platform;
    KiCastleRooftopAdapter *castle_rooftop;
    KiChicagoRooftopAdapter *chicago_rooftop;
    KiChicagoRooftopDisplay *chicago_rooftop_display;
    uint64_t chicago_rooftop_epoch;
    void *chicago_rooftop_frames[3]; /* Two display buffers plus records scratch. */
    KiN64FallCache sky_platform_cache;
    uint8_t *bank;
    KiSimulation *fall_view;       /* Borrowed banktail; no large stack copy in falls. */
    unsigned arena, bank_capacity; /* Capacity required before opening projected8. */
    unsigned spark_bank_begin, spark_bank_end; /* Free interval in a software arena bank. */
    bool loaded, coliseum_bound;
} KiN64ArenaRenderer;

const KiArenaSpec *ki_n64_arena_spec(unsigned arena);
void ki_n64_arena_open(KiN64ArenaRenderer *, unsigned, void *, int, KiStageWorkspace *);
void ki_n64_arena_retain_workspace(KiN64ArenaRenderer *, KiStageWorkspace *);
void ki_n64_arena_close(KiN64ArenaRenderer *);
void ki_n64_arena_reset(KiN64ArenaRenderer *, KiGame *, unsigned, unsigned, unsigned);
unsigned ki_n64_arena_camera_scroll(unsigned, int32_t);
void ki_n64_arena_prepare(KiN64ArenaRenderer *, unsigned);
void ki_n64_arena_back(KiN64ArenaRenderer *, surface_t *, const KiGame *);
/* Returns true when a callback prepared fighters before backdrop completion. */
bool ki_n64_arena_back_with_copy(KiN64ArenaRenderer *, surface_t *, const KiGame *,
                                 bool (*copy)(const uint16_t *, surface_t *, const KiGame *),
                                 void (*prepare)(surface_t *, const KiGame *));
void ki_n64_arena_front(KiN64ArenaRenderer *, surface_t *, const KiGame *);
void ki_n64_arena_finish(KiN64ArenaRenderer *, surface_t *);
void ki_n64_arena_serial_profile(KiN64ArenaRenderer *, bool);

/* Returns false for split back/actor/front renderers; true after projected composition. */
bool ki_n64_arena_compose(KiN64ArenaRenderer *, surface_t *, const KiGame *);
bool ki_n64_arena_compose_live(KiN64ArenaRenderer *, surface_t *, const KiGame *);
void ki_n64_arena_invalidate_live_scene(KiN64ArenaRenderer *);

void ki_n64_chicago_rooftop_inputs_changed(KiN64ArenaRenderer *);
void ki_n64_chicago_rooftop_tick_begin(KiN64ArenaRenderer *, const KiGame *);
void ki_n64_chicago_rooftop_tick_end(KiN64ArenaRenderer *, KiGame *);
