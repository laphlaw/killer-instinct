#ifndef KI_N64_BACKGROUND_HALF_DOMAIN_H
#define KI_N64_BACKGROUND_HALF_DOMAIN_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    size_t examined, violations;
} KiN64BackgroundHalfDomain;

static inline KiN64BackgroundHalfDomain ki_n64_background_half_domain(const uint16_t *keys,
                                                                      size_t count) {
    KiN64BackgroundHalfDomain r = {0, 0};
    for (size_t i = 0; i < count; ++i) {
        unsigned p = keys[i];
        r.violations +=
            ((p & 0xf800u) == 0xf800u) || ((p & 0x07c0u) == 0x07c0u) || ((p & 0x003eu) == 0x003eu);
        ++r.examined;
    }
    return r;
}
#endif
