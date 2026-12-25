/* Minimal physical boot/video control: same SDK/IPL3, no game, SD or logging. */
#include <libdragon.h>
#include "platform/n64/src/diagnostics/boot/boot_screen.h"

int main(void) {
    timer_init();
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 2, GAMMA_NONE, FILTERS_DISABLED);
    joypad_init();
    for (;;) {
        joypad_poll();
        joypad_buttons_t held = joypad_get_buttons(JOYPAD_PORT_1);
        surface_t *fb = display_get();
        ki_boot_clear(fb);
        ki_boot_text(fb, 12, 24,
                     held.a ? "KI N64 VIDEO TEST\n\nCPU and video running\n\nP1 A: HELD"
                            : "KI N64 VIDEO TEST\n\nCPU and video running\n\nP1 A: released");
        display_show(fb);
    }
}
