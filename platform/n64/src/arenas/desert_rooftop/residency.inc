static void open_desert_rooftop(KiN64ArenaRenderer *r, void *bank, int bytes, KiStageWorkspace *w) {
    uint64_t load_begin = get_ticks();
    assertf(bytes == 748544 && w && w->image.buffer && w->interpolated.buffer,
            "Sunset bank/workspace invalid");
    uint8_t *base = CachedAddr(bank);
    size_t context = align8(bytes);
    size_t palette = align8(context + sizeof(KiProjectedAdapter));

    enum { DESERT_PACKET_BYTES = 80800 };

    size_t packet = align8(palette + 3104),
           cache = (packet + DESERT_PACKET_BYTES + 15u) & ~(size_t)15u;
    r->projected = (void *)(base + context);
    read_extra("/stage7/palette.bin", base + palette, 3104);
    uint64_t bind_begin = get_ticks();
    if (!ki_projected_bind8(r->projected, CachedAddr(w->image.buffer), 153600,
                            CachedAddr(w->interpolated.buffer), 153600, CachedAddr(w->half_pixels),
                            154112, CachedAddr(w->references), 19200, base, bytes, base + palette,
                            3104)) {
        ki_n64_fatal("Sunset bind failed");
    }
    unsigned normal_bind_us = TIMER_MICROS(get_ticks() - bind_begin);
    uint64_t packet_begin = get_ticks();
    read_extra("/stage8/fall.bin", base + packet, DESERT_PACKET_BYTES);
    unsigned packet_read_us = TIMER_MICROS(get_ticks() - packet_begin);
    int h = ki_n64_asset_open("/stage8/fall-cache.bin");
    assertf(h >= 0, "Sunset fall cache missing");
    int cached_bytes = ki_n64_asset_size(h);
    ki_n64_asset_close(h);
    assertf(cached_bytes > 0 && (unsigned)cached_bytes < r->bank_capacity,
            "Sunset fall cache extent invalid");
    size_t cached = (r->bank_capacity - (unsigned)cached_bytes) & ~(size_t)15u;
    /* Temporary compressed input occupies banktail, disjoint from normal data,
     * original packet and complete decoded output including SDK margin. */
    assertf(cache <= cached, "Sunset fall cache input aliases retained data");
    uint64_t cache_read_begin = get_ticks();
    read_extra("/stage8/fall-cache.bin", base + cached, cached_bytes);
    unsigned cache_read_us = TIMER_MICROS(get_ticks() - cache_read_begin);
    uint64_t cache_bind_begin = get_ticks();
    KiN64FallCache descriptor;
    if (!ki_n64_fall_cache_bind(&descriptor, base + cached, cached_bytes, base + packet,
                                DESERT_PACKET_BYTES, 8)) {
        ki_n64_fatal("Sunset lossless fall cache bind failed");
    }
    unsigned cache_bind_us = TIMER_MICROS(get_ticks() - cache_bind_begin);
    ki_n64_audio_load_service();
    size_t capacity = offsetof(KiFallAsset, first) + descriptor.output_capacity;
    size_t view = align8(cache + capacity), end = view + sizeof(KiSimulation);
    assertf(cache + capacity <= cached && end <= cached, "Sunset retained bank capacity exceeded");
    uint64_t decode_begin = get_ticks();
    if (!ki_n64_fall_cache_decode(&descriptor, (void *)(base + cache), capacity, false)) {
        ki_n64_fatal("Sunset fall cache expansion failed");
    }
    unsigned decode_us = TIMER_MICROS(get_ticks() - decode_begin);
    ki_n64_audio_load_service();
    /* Decoder restores original metadata/palette/packet pointers in the output;
     * the local descriptor and compressed bytes are not needed by composition. */
    r->projected->fall = (void *)(base + cache);
    r->fall_view = (void *)(base + view);
    r->projected->convert = stage_decode_rsp_to_rgba;
    r->projected->inverse = stage_decode_rsp_to_bgr;
    size_t panorama = (end + 15u) & ~(size_t)15u;
    size_t effects = panorama + KI_DESERT_ROOFTOP_PANORAMA_BYTES;
    size_t materials = effects + KI_DESERT_ROOFTOP_EFFECT_BYTES;
    size_t flying =
        materials + sizeof r->projected->materials->texture +
        KI_DESERT_ROOFTOP_TILE_COUNT * KI_DESERT_ROOFTOP_MATERIAL_TEXELS * sizeof(uint16_t);
    end = flying + KI_DESERT_ROOFTOP_FLYING_BYTES;
    assertf(end <= r->bank_capacity, "Sunset background exceeds retained bank");
    ki_desert_rooftop_prepare_panorama(r->projected, (void *)(base + panorama));
    ki_desert_rooftop_prepare_screen_effects(r->projected, (void *)(base + effects));
    ki_desert_rooftop_prepare_materials(r->projected, (void *)(base + materials));
    ki_desert_rooftop_prepare_flying(r->projected, base + flying);
    memset(&r->flat, 0, sizeof r->flat);
    r->flat.cache_bytes = bytes;
    debugf("PROJECTED_RESIDENT arena=8 context=%u fall_cache=%u fall_view=%u used=%u capacity=%u "
           "workspace=480512\n",
           (unsigned)sizeof(KiProjectedAdapter), (unsigned)capacity, (unsigned)sizeof(KiSimulation),
           (unsigned)end, r->bank_capacity);
    debugf("FALL_CACHE_LOAD stage=8 cached_bytes=%u sdk_capacity=%u decode_us=%u load_us=%u "
           "normal_bind_us=%u packet_read_us=%u cache_read_us=%u cache_bind_us=%u\n",
           (unsigned)cached_bytes, (unsigned)descriptor.output_capacity, decode_us,
           (unsigned)TIMER_MICROS(get_ticks() - load_begin), normal_bind_us, packet_read_us,
           cache_read_us, cache_bind_us);
}
