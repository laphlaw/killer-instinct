#include "ki2_screen_flash.h"
#include <string.h>

int ki2_screen_flash(uint16_t pixels[76800], unsigned amount, unsigned mode) {
    if (!pixels || amount > 255 || mode > 255) {
        return 0;
    }
    if (amount > 31) {
        amount = 31;
    }
    if (mode >= 128) {
        amount ^= 31;
        amount = amount >= 2 ? amount - 2 : 0;
        mode &= 127;
    }
    unsigned level = amount;
    if (mode == 2) {
        amount <<= 10;
    } else if (mode == 1 || mode == 4) {
        amount |= amount << 5 | amount << 10;
    }
    uint64_t color = (uint64_t)amount * UINT64_C(0x0001000100010001);
    for (unsigned i = 0; i < 76800; i += 4) {
        uint64_t value = color;
        if (level < 29) {
            uint64_t before;
            memcpy(&before, pixels + i, 8);
            uint64_t sum = before + color,
                     carry = (before ^ color ^ sum) & UINT64_C(0x8420842084208420);
            value = sum | (carry - (carry >> 5));
        }
        memcpy(pixels + i, &value, 8);
    }
    return 1;
}

uint16_t ki2_screen_flash_advance(uint16_t trigger) {
    return (trigger & 255) ? (uint16_t)(trigger - 1) : trigger;
}
