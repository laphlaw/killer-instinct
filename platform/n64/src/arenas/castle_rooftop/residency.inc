static void open_castle_rooftop(KiN64ArenaRenderer *r, void *bank, int bytes, KiStageWorkspace *w) {
    assertf(bytes == 523264 && w && w->image.buffer, "Storm bank/workspace invalid");
    uint8_t *base = CachedAddr(bank);
    size_t context = align8(bytes);
    size_t palette = align8(context + sizeof(KiCastleRooftopAdapter));
    size_t packet = align8(palette + 3104), cache = align8(packet + 118752);
    size_t view = align8(cache + sizeof(KiFallAsset)), end = view + sizeof(KiSimulation);
    assertf(end <= r->bank_capacity, "Storm retained bank capacity exceeded");
    /* The native fall converter reads directly from the decoded backdrop in 16-byte bands. */
    size_t padding = (16u - ((uintptr_t)(base + cache) & 15u)) & 15u;
    if (padding <= r->bank_capacity - end) {
        cache += padding;
        view += padding;
        end += padding;
    }
    r->castle_rooftop = (void *)(base + context);
    r->fall_view = (void *)(base + view);
    read_extra("/stage7/palette.bin", base + palette, 3104);
    if (!ki_castle_rooftop_bind(r->castle_rooftop, CachedAddr(w->image.buffer), 153600,
                                CachedAddr(w->interpolated.buffer), 153600,
                                CachedAddr(w->half_pixels), 154112, CachedAddr(w->references),
                                19200, base, bytes, base + palette, 3104)) {
        ki_n64_fatal("Storm bind failed");
    }
    read_extra("/stage6/fall.bin", base + packet, 118752);
    if (!ki_castle_rooftop_attach_fall(r->castle_rooftop, (void *)(base + cache), base + packet,
                                       118752)) {
        ki_n64_fatal("Storm fall bind failed");
    }
    size_t panorama = (end + 15u) & ~(size_t)15u;
    size_t panorama_end = panorama + 204u * 960 * sizeof(uint16_t);
    if (panorama_end <= r->bank_capacity) {
        uint16_t *texture = (void *)(base + panorama);
        ki_rooftop_prepare_panorama(texture, base + r->castle_rooftop->screen.background, 204);
        for (unsigned i = 0; i < 204u * 960; ++i) {
            texture[i] = ki_projected_bgr_to_rgba(texture[i]);
            if ((i & 8191u) == 8191u && ki_n64_audio_load_yields()) {
                ki_n64_audio_load_service();
            }
        }
        data_cache_hit_writeback(texture, 204u * 960 * sizeof *texture);
        r->castle_rooftop->fast_panorama = texture;
        end = panorama_end;
    }
    r->castle_rooftop->convert = stage_decode_rsp_to_rgba;
    r->castle_rooftop->inverse = stage_decode_rsp_to_bgr;
    memset(&r->flat, 0, sizeof r->flat);
    r->flat.cache_bytes = bytes;
    debugf("PROJECTED_RESIDENT arena=6 context=%u fall_cache=%u fall_view=%u used=%u capacity=%u "
           "workspace=480512\n",
           (unsigned)sizeof(KiCastleRooftopAdapter), (unsigned)sizeof(KiFallAsset),
           (unsigned)sizeof(KiSimulation), (unsigned)end, r->bank_capacity);
}
