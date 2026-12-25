#include <libdragon.h>
#include <malloc.h>

int main(void) {
    debug_init_isviewer();
    timer_init();
    dfs_init(DFS_DEFAULT_LOCATION);
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 2, GAMMA_NONE, FILTERS_DISABLED);
    const unsigned bytes = 65536;
    void *buffer = malloc_uncached(bytes);
    assert(buffer);
    pi_addr_t source = dfs_rom_addr("/glacius/cache.bin");
    assert(source);
    debugf("KI PI memory=%d bytes=%u source=%08lx\n", get_memory_size(), bytes,
           (unsigned long)source);
    for (unsigned i = 0; i < 16; ++i) {
        uint32_t start = TICKS_READ();
        dma_read(buffer, source, bytes);
        uint32_t us = TIMER_MICROS(TICKS_READ() - start);
        assert(((uint32_t *)buffer)[0] == 0x4b494743);
        debugf("KI PI sample=%u bytes=%u us=%lu\n", i, bytes, us);
    }
    free_uncached(buffer);
    debugf("KI PI COMPLETE\n");
    for (;;) {
        surface_t *fb = display_get();
        graphics_fill_screen(fb, 0);
        display_show(fb);
    }
}
