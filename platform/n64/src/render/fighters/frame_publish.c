#include <libdragon.h>
#include "frame_publish.h"
#include "platform/n64/src/render/controls/cpu_render_controls_internal.h"

void ki_n64_frame_publish(volatile const void *pixels, unsigned long bytes) {
    ki_n64_cpu_frame_publish(pixels, bytes);
}

/* Keep original painters/behavior in the shared source. Only these three
 * complete-frame publication calls (actor end, tint, flash) use this adapter. */
#include "ki_platform.h"
#include "platform/n64/src/render/display/frame_acquire.h"
#undef ki_cpu_read_begin
#define ki_cpu_read_begin ki_n64_frame_acquire
#undef ki_cpu_write_end
#define ki_cpu_write_end ki_n64_frame_publish
#include "raw_fighters.c"

/* Keep the accepted diagnostic counter observable without changing its painter. */
unsigned raw_skips(void) {
    return ki_raw_prepare_skips;
}
