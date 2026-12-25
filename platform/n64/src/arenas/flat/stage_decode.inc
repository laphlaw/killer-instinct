/* Shared by the game's stage_decode_controls.c and the component ROMs'
 * stage_decode_rsp.c. The including file defines overlay_id, stage_decode_command
 * and stage_decode_reset. */
/* Keep the public8-byte DMA alignment contract even though SDK invalidate
 * requires complete16-byte cachelines. Publish only shared edge lines before
 * relinquishing them; complete interior lines will be overwritten by RSP. */
static void stage_decode_relinquish(uint16_t *output) {
    uint8_t *p = CachedAddr(output);

    enum { BYTES = 76800 * sizeof(uint16_t) };

    if ((uintptr_t)p & 15) {
        data_cache_hit_writeback(p - 8, 16);
        data_cache_hit_writeback(p + BYTES - 8, 16);
        data_cache_hit_invalidate(p - 8, BYTES + 16);
    } else {
        data_cache_hit_invalidate(p, BYTES);
    }
}

void stage_decode_rsp_decode(const uint16_t *keys, const uint32_t *references, uint16_t *raw,
                             uint16_t *half) {
    assertf(overlay_id, "Glacius RSP overlay is not initialized");
    assertf(!((uintptr_t)raw & 7) && !((uintptr_t)half & 7),
            "Glacius RSP outputs must be 8-byte aligned");
    assertf(!((uintptr_t)references & 7), "Glacius RSP references must be 8-byte aligned");
    data_cache_hit_writeback((void *)references, 4800 * sizeof(*references));
    /* The CPU relinquishes these complete surfaces to RSP DMA. No dirty CPU
     * line may later evict over a freshly decoded image. Callers must finish
     * previous GPU reads before reusing these same output surfaces. */
    stage_decode_relinquish(raw);
    stage_decode_relinquish(half);
    for (unsigned band = 0; band < 60; ++band) {
        unsigned neighbor =
            band < 59 ? references[(band + 1) * 80] : references[4799] + 3 * 320 + 3;
        rspq_write(overlay_id, stage_decode_command(keys), PhysicalAddr(keys),
                   PhysicalAddr(references + band * 80), PhysicalAddr(raw + band * 1280),
                   PhysicalAddr(half + band * 1280), keys[neighbor]);
    }
    rspq_flush();
}

void stage_decode_rsp_to_rgba(const uint16_t *source, uint16_t *output) {
    enum { BYTES = 320 * 240 * 2 };

    assertf(source && output, "Frame conversion requires complete buffers");
    uintptr_t src = PhysicalAddr(source), dst = PhysicalAddr(output);
    assertf(!((src | dst) & 7), "Frame conversion buffers must be 8-byte aligned");
    uintptr_t distance = src > dst ? src - dst : dst - src;
    assertf(src == dst || distance >= BYTES, "Frame conversion buffers partially overlap");
    stage_decode_rsp_init();
    /* Publish source data and relinquish the destination before DMA by
     * visiting the resident cache lines. Shared edge bytes are preserved. */
    data_cache_writeback_invalidate_all();
    rspq_write(overlay_id, 1, src, dst);
    rspq_wait();
}

void stage_decode_rsp_close(void) {
    if (!overlay_id) {
        return;
    }
    rspq_wait();
    rspq_overlay_unregister(overlay_id);
    overlay_id = 0;
    stage_decode_reset();
}

void stage_decode_rsp_to_bgr(const uint16_t *source, uint16_t *output) {
    enum { BYTES = 320 * 240 * 2 };

    assertf(source && output, "Frame conversion requires complete buffers");
    uintptr_t src = PhysicalAddr(source), dst = PhysicalAddr(output);
    assertf(!((src | dst) & 7), "Frame conversion buffers must be 8-byte aligned");
    uintptr_t distance = src > dst ? src - dst : dst - src;
    assertf(src == dst || distance >= BYTES, "Frame conversion buffers partially overlap");
    stage_decode_rsp_init();
    if (src != dst) {
        data_cache_hit_writeback(CachedAddr(source), BYTES);
    }
    /* Writeback preserves composed in-place input and any adjacent bytes
     * sharing cachelines with an8-byte-aligned destination. Invalidating
     * relinquishes CPU ownership before DMA; no stale dirty line can later
     * overwrite the RSP result. Do not touch the buffers until the wait ends. */
    data_cache_hit_writeback_invalidate(CachedAddr(output), BYTES);
    rspq_write(overlay_id, 2, src, dst);
    rspq_wait();
}
