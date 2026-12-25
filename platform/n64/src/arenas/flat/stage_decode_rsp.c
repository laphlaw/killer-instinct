#include "stage_decode_rsp.h"
#include "platform/n64/src/diagnostics/boot_trace.h"
#include <libdragon.h>

DEFINE_RSP_UCODE(rsp_stage_decode);

static uint32_t overlay_id;

void stage_decode_rsp_init(void) {
    if (overlay_id) {
        return;
    }
    KI_BOOT_TRACE("08O: Before RSP queue init", 0);
    rspq_init();
    KI_BOOT_TRACE("08P: Before overlay register", 0);
    overlay_id = rspq_overlay_register(&rsp_stage_decode);
    KI_BOOT_TRACE("08Q: Overlay registered", overlay_id);
}

static unsigned stage_decode_command(const uint16_t *keys) {
    (void)keys;
    return 0;
}

static void stage_decode_reset(void) {}

#include "stage_decode.inc"
