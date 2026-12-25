#pragma once
#include <surface.h>

/* CPU compositor tag only, unused by the pinned SDK. BGR pixels must be
 * converted before any RDP/display use; this does not define a GPU format. */
enum { KI_N64_SURFACE_BGR_FLAG = 0x0040u };
#if defined(__cplusplus)
static_assert(!(KI_N64_SURFACE_BGR_FLAG &
                (SURFACE_FLAGS_TEXFORMAT | SURFACE_FLAGS_OWNEDBUFFER | SURFACE_FLAGS_TEXINDEX)),
              "SDK surface BGR tag collision");
#else
_Static_assert(!(KI_N64_SURFACE_BGR_FLAG &
                 (SURFACE_FLAGS_TEXFORMAT | SURFACE_FLAGS_OWNEDBUFFER | SURFACE_FLAGS_TEXINDEX)),
               "SDK surface BGR tag collision");
#endif
#define KI_SURFACE_BGR(surface) (((surface)->flags & KI_N64_SURFACE_BGR_FLAG) != 0)

static inline void ki_n64_surface_set_bgr(surface_t *surface, unsigned bgr) {
    surface->flags = (uint16_t)((surface->flags & ~KI_N64_SURFACE_BGR_FLAG) |
                                (bgr ? KI_N64_SURFACE_BGR_FLAG : 0));
}

#define KI_SURFACE_SET_BGR(surface, bgr) ki_n64_surface_set_bgr((surface), (bgr))

static inline surface_t ki_n64_cpu_surface(uint16_t *pixels, unsigned bgr) {
    surface_t surface;
    surface.flags = FMT_RGBA16;
    surface.width = 320;
    surface.height = 240;
    surface.stride = 640;
    surface.buffer = pixels;
    KI_SURFACE_SET_BGR(&surface, bgr);
    return surface;
}
