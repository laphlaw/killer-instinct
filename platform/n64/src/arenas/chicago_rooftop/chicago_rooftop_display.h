#pragma once
#include "chicago_rooftop_adapter.h"

/* A complete mode0 pre-HUD publication, never an ROI canvas. Caller owns an
 * immutable stage/actor-input lifetime and advances epoch for palette CONTENT,
 * setters or other mutable callback inputs. This capability is granted only
 * to the platform's known deterministic projected_actors implementation.
 * Reset/rebind/close must invalidate. Telemetry records actual executed work. */
typedef struct {
    KiChicagoRooftopAdapter *s;
    KiGame *key;
    uint16_t *dest[3];
    KiChicagoRooftopActorsDraw actors;
    void *ctx;
    const void *bank;
    size_t bank_bytes;
    uint64_t epoch;
    unsigned valid;
    uint16_t row[320];
} KiChicagoRooftopDisplay;

int ki_chicago_rooftop_display_bind(KiChicagoRooftopDisplay *, KiChicagoRooftopAdapter *, KiGame *,
                                    const void *, size_t);
/* Grant only an actual complete display/records allocation; physical aliases
 * and overlaps with the retained bank/planes are rejected without writes. */
int ki_chicago_rooftop_display_allow(KiChicagoRooftopDisplay *, uint16_t *, size_t);
void ki_chicago_rooftop_display_invalidate(KiChicagoRooftopDisplay *);
int ki_chicago_rooftop_display_tick_end(KiChicagoRooftopDisplay *, KiGame *,
                                        KiChicagoRooftopActorsDraw, void *, uint64_t);
/* Previous GPU users must have finished. Miss leaves every destination byte
 * untouched; caller performs ordinary compose. Copy preserves source history. */
int ki_chicago_rooftop_display_copy(KiChicagoRooftopDisplay *, uint16_t *, const KiGame *,
                                    KiChicagoRooftopActorsDraw, void *, uint64_t);
