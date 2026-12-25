/* Deliberately exhaust RSPQ slots so the SummerCart crash record can be read back. */
#include <libdragon.h>
#include <usb.h>
#include "platform/n64/src/render/display/pitched_copy.h"

static uint32_t probe_io_read(uint32_t address);
static void probe_io_write(uint32_t address, uint32_t value);
#define io_read probe_io_read
#define io_write probe_io_write
#include "platform/n64/src/diagnostics/crash_log.h"
#undef io_read
#undef io_write

extern rsp_ucode_t rsp_pitched_copy;

static bool emulate_cart;
static uint32_t stack_magic;
static uint32_t overlay_page[KI_CRASH_CART_BYTES / sizeof(uint32_t)];

static uint32_t probe_io_read(uint32_t address) {
    if (!emulate_cart) {
        return io_read(address);
    }
    return address == 0x1fff000c ? 0x53437632 : 0;
}

static void probe_io_write(uint32_t address, uint32_t value) {
    if (!emulate_cart) {
        io_write(address, value);
        return;
    }
    if (address == KI_CRASH_STACK_ADDRESS) {
        stack_magic = value;
    }
    if (address < KI_CRASH_RSP_ADDRESS || address >= KI_CRASH_CART_ADDRESS) {
        return;
    }
    const unsigned index = (address - KI_CRASH_RSP_ADDRESS) / sizeof(uint32_t);
    overlay_page[index] = value;
    if (index || value != KI_CRASH_RSP_MAGIC) {
        return;
    }

    /* Export the same words over ISViewer when Ares has no SummerCart. */
    const unsigned bytes = 8 + (RSPQ_MAX_OVERLAYS - 1) * (4 + KI_CRASH_RSP_NAME) +
                           overlay_page[1] * sizeof(KiCrashRspEvent);
    for (unsigned i = 0; i * sizeof(uint32_t) < bytes; i += 8) {
        debugf("RSP_OVERLAY_PAGE %03x %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\n", i,
               overlay_page[i], overlay_page[i + 1], overlay_page[i + 2], overlay_page[i + 3],
               overlay_page[i + 4], overlay_page[i + 5], overlay_page[i + 6], overlay_page[i + 7]);
    }
    debugf("RSP_OVERLAY_END stack_magic=%08lx\n", stack_magic);
}

static const char *const names[] = {"probe_01", "probe_02", "probe_03", "probe_04",
                                    "probe_05", "probe_06", "probe_07", "probe_08",
                                    "probe_09", "probe_10", "probe_11", "probe_replacement"};

static rsp_ucode_t overlays[sizeof names / sizeof *names];
static _Alignas(16) uint8_t overlay_data[sizeof names / sizeof *names][4096];

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    emulate_cart = io_read(0x1fff000c) != 0x53437632;
    const size_t bytes = (const uint8_t *)rsp_pitched_copy.data_end - rsp_pitched_copy.data;
    assert(bytes <= sizeof *overlay_data);
    ki_crash_match_begin((KiCrashMatch){.arena = 20, .bout = 10, .tick = 33095});
    ki_crash_log_init();
    rdpq_init();

    uint32_t first = 0;
    for (unsigned i = 0; i < sizeof names / sizeof *names; ++i) {
        if (i == 11) {
            rspq_wait();
            rspq_overlay_unregister(first);
        }
        memcpy(overlay_data[i], rsp_pitched_copy.data, bytes);
        overlays[i] = rsp_pitched_copy;
        overlays[i].name = names[i];
        overlays[i].data = overlay_data[i];
        overlays[i].data_end = overlay_data[i] + bytes;
        uint32_t id = rspq_overlay_register(&overlays[i]);
        if (!i) {
            first = id;
        }
    }
    rspq_wait();
    debugf("RSP_CRASH_PROBE table full\n");
    static _Alignas(16) uint16_t frame[320 * 240];
    static _Alignas(16) uint8_t source[648];
    assert(!ki_n64_pitched_copy(frame, source, sizeof source, source, 0, 1, 648));
    frame[0] = 0xffff;
    assert(!ki_n64_pitched_bgr15_valid(frame, 320 * 240));
    ki_n64_pitched_bgr15_normalize(frame, 320 * 240);
    assert(frame[0] == 0x7fff && ki_n64_pitched_bgr15_valid(frame, 320 * 240));
    debugf("PITCHED_FALLBACK passed=1\n");
    rspq_overlay_register(&rsp_pitched_copy);
    assertf(false, "Expected the RSP overlay allocation to fail");
    return 0;
}

char __real_usb_write(int datatype, const void *data, int size);

char __wrap_usb_write(int datatype, const void *data, int size) {
    if (datatype == DATATYPE_TEXT && size > 0 && ki_crash_log_text(data, size)) {
        return 1;
    }
    return __real_usb_write(datatype, data, size);
}
