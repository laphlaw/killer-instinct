/* Draw the hit flash and convert Coliseum's finished plane to RGBA in one pass. Linked through
 * --wrap of ki_coliseum_compose and ki_fighters_flash. */
#include <libdragon.h>

#include "platform/n64/src/arenas/coliseum/coliseum_adapter.h"
#include "platform/n64/src/render/display/surface_format.h"
#include "platform/n64/src/render/fighters/fighter_runtime.h"

int __real_ki_coliseum_compose(KiColiseumAdapter *, uint16_t *, const KiGame *,
                               KiColiseumActorsDraw, void *);
void __real_ki_fighters_flash(KiSurface *, unsigned);

/* The frozen layered adapter calls flash after foreground, then immediately
 * converts that plane. Bind the handoff only for that adapter's draw. */
static KiColiseumConvert saved_convert;
static uint16_t *fused_source, *fused_dest;
static unsigned fused_level;

void __wrap_ki_fighters_flash(KiSurface *frame, unsigned level) {
    if (fused_source && KI_SURFACE_BGR(frame) && CachedAddr(frame->buffer) == fused_source &&
        ki_n64_flash_convert_allowed(fused_source, fused_dest, level)) {
        assert(!fused_level);
        fused_level = level;
    } else {
        __real_ki_fighters_flash(frame, level);
    }
}

static void fused_convert(const uint16_t *src, uint16_t *dst) {
    if (fused_level) {
        assert(src == fused_source && dst == fused_dest);
        ki_n64_flash_convert(src, dst, fused_level);
        fused_level = 0;
    } else {
        saved_convert(src, dst);
    }
}

int __wrap_ki_coliseum_compose(KiColiseumAdapter *a, uint16_t *rgba, const KiGame *g,
                               KiColiseumActorsDraw actors, void *context) {
    if (!a || !rgba || !g || !actors) {
        return 0;
    }
    assert(!fused_source && !fused_level);
    saved_convert = a->convert;
    fused_source = a->bgr;
    fused_dest = rgba;
    a->convert = fused_convert;
    int ok = __real_ki_coliseum_compose(a, rgba, g, actors, context);
    assert(!fused_level);
    a->convert = saved_convert;
    fused_source = NULL;
    fused_dest = NULL;
    return ok;
}
