static void open_sky_platform(KiN64ArenaRenderer *r, void *bank, int bytes, KiStageWorkspace *w) {
    assertf(bytes == 1966592 && w && w->half_pixels, "Sky bank/workspace invalid");
    uint8_t *base = CachedAddr(bank), *half = CachedAddr(w->half_pixels);
    size_t palette = align8(bytes), end = palette + 3104;
    assertf(end <= r->bank_capacity, "Sky normal palette capacity exceeded");
    r->sky_platform = (void *)half;
    read_extra("/stage7/palette.bin", base + palette, 3104);
    if (!ki_sky_platform_bind_normal(r->sky_platform, CachedAddr(w->image.buffer), 153600,
                                     CachedAddr(w->interpolated.buffer), 153600, half, 154112,
                                     CachedAddr(w->references), 19200, base, bytes, base + palette,
                                     3104)) {
        ki_n64_fatal("Sky bind failed");
    }
    read_extra("/stage9/fall.bin", half + KI_SKY_PLATFORM_FALL_PACKET_OFFSET,
               KI_SKY_PLATFORM_FALL_PACKET_BYTES);
    const uint8_t *packet = half + KI_SKY_PLATFORM_FALL_PACKET_OFFSET;
    const size_t cached = (end + 15u) & ~(size_t)15u;
    const char *fall_path = "/stage9/fall-cache.bin";
    int h = ki_n64_asset_open(fall_path);
    assertf(h >= 0, "Sky fall cache missing");
    int stored_bytes = ki_n64_asset_size(h);
    _Alignas(8) uint8_t signature[4];
    bool header = ki_n64_asset_read_at(h, 0, signature, sizeof signature);
    ki_n64_asset_close(h);
    assertf(header && stored_bytes > 0 && cached + (unsigned)stored_bytes <= r->bank_capacity,
            "Sky fall cache extent invalid");
    if (memcmp(signature, "DCA5", sizeof signature) == 0) {
        int indexed_bytes = 0;
        if (!ki_n64_asset_load_into(fall_path, base + cached, r->bank_capacity - cached,
                                    &indexed_bytes) ||
            indexed_bytes <= 0 ||
            !ki_sky_platform_bind_fall_backdrop(r->sky_platform, base + cached, indexed_bytes) ||
            !ki_fall_metadata_open(&r->sky_platform_cache.metadata, packet,
                                   KI_SKY_PLATFORM_FALL_PACKET_BYTES, KI1_STAGE_SKY_PLATFORM)) {
            ki_n64_fatal("Sky indexed fall cache bind failed");
        }
        end = cached + indexed_bytes;
    } else {
        read_extra(fall_path, base + cached, stored_bytes);
        if (!ki_n64_fall_cache_bind(&r->sky_platform_cache, base + cached, stored_bytes, packet,
                                    KI_SKY_PLATFORM_FALL_PACKET_BYTES, KI1_STAGE_SKY_PLATFORM)) {
            ki_n64_fatal("Sky lossless fall cache bind failed");
        }
        end = cached + stored_bytes;
    }
    /* Keep a body-only view for the falling fighter until the landing scene
     * rebinds it along with the fall cache. */
    size_t view = align8(end);
    end = view + sizeof(KiSimulation);
    assertf(end <= r->bank_capacity, "Sky normal fall view capacity exceeded");
    r->fall_view = (void *)(base + view);
    /* The sky fall rebind clears spark storage before repurposing the bank. */
    r->spark_bank_begin = end;
    r->spark_bank_end = r->bank_capacity;
    r->sky_platform->convert = stage_decode_rsp_to_rgba;
    r->sky_platform->inverse = stage_decode_rsp_to_bgr;
    memset(&r->flat, 0, sizeof r->flat);
    r->flat.cache_bytes = bytes;
    debugf("PROJECTED_RESIDENT arena=9 context=%u fall_packet_offset=%u fall_packet_bytes=%u "
           "normal_used=%u capacity=%u workspace=480512\n",
           (unsigned)sizeof(KiSkyPlatformAdapter), KI_SKY_PLATFORM_FALL_PACKET_OFFSET,
           KI_SKY_PLATFORM_FALL_PACKET_BYTES, (unsigned)end, r->bank_capacity);
}
