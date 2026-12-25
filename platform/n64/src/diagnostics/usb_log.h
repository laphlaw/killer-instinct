#pragma once
/* USB log transport, linked through --wrap=usb_write and compiled into main.c.
 * N64_CART_USB_TRACE=1 sends log text over SummerCart USB. */
#include <libdragon.h>
#include <usb.h>
#include "platform/n64/src/diagnostics/crash_log.h"

#ifndef KI_N64_CART_USB_TRACE
#define KI_N64_CART_USB_TRACE 0
#endif
#if KI_N64_CART_USB_TRACE
#define KI_USB_LOG_TO_SC64 1
#else
#define KI_USB_LOG_TO_SC64 0
#endif

static bool quiet_usb_log;

char __real_usb_write(int datatype, const void *data, int size);

char __wrap_usb_write(int datatype, const void *data, int size) {
    if (datatype == DATATYPE_TEXT && size > 0 && ki_crash_log_text(data, size)) {
        return 1;
    }
    /* SC64 USB text sends can wait for a host. Keep the crash record above
     * and let the normal cartridge run without that dependency. */
    if (!KI_USB_LOG_TO_SC64 && datatype == DATATYPE_TEXT && usb_getcart() == CART_SC64) {
        return 1;
    }
    if (quiet_usb_log && datatype == DATATYPE_TEXT) {
        if (!(size >= 16 && !memcmp(data, "ASSERTION FAILED", 16)) &&
            !(size >= 13 && !memcmp(data, "CPU EXCEPTION", 13))) {
            return 1;
        }
        quiet_usb_log = false;
    }
    return __real_usb_write(datatype, data, size);
}
