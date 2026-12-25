/* Startup, up to the first frame. */

static void boot_audio_init(void) {
    if (!ki_audio_exact_set(4)) {
        ki_n64_fatal("Exact audio sample extraction initialization failed");
    }
    if (!ki_audio_mixer_direct_set(1)) {
        ki_n64_fatal("Exact audio output initialization failed");
    }
    KI_BOOT_AUDIO_TRACING(true);
    if (!ki_n64_audio_init()) {
        KI_BOOT_AUDIO_FAILED();
        ki_n64_fatal("Native audio assets/decoder initialization failed");
    }
    KI_BOOT_AUDIO_TRACING(false);
}

static void boot_devices(GameLoop *loop) {
    loop->emulator_log = debug_init_isviewer();
    if (!loop->emulator_log) {
        loop->usb_log = debug_init_usblog();
    }
    debugf("LOG_BACKEND usb=%u scratch_offset=0x03ff0000 scratch_bytes=65536\n", loop->usb_log);
    KI_BOOT_NOTE("02: Before controllers");
    KI_BOOT_TIMER();
    joypad_init();
    KI_BOOT_NOTE("03: Before RAM check");
    if (get_memory_size() != 8 * 1024 * 1024) {
        ki_n64_fatal("8 MiB Expansion Pak required");
    }
    KI_BOOT_NOTE("04: Before ROM filesystem");
    dfs_init(DFS_DEFAULT_LOCATION);
    asset_init_compression(2);
    ki_n64_opening_early();
    KI_BOOT_NOTE("05: Before asset init");
    ki_n64_assets_init();
    KI_BOOT_NOTE("06: Asset init returned");
    KI_BOOT_DISPLAY();
    KI_BOOT_NOTE("07: Before RDP init");
    rdpq_init();
    register_VI_handler(vi);
    /* Keep the resident audio allocations together before the arena bank.
     * The freed decode buffer then fits back into the available tail heap. */
    KI_BOOT_AUDIO_BEFORE_ARENA(boot_audio_init());
}

static void boot_arena_bank(GameLoop *loop) {
    KI_BOOT_NOTE("08: Before initial arena load");
    /* Reserve the largest retained KIGCv2 bank before UI allocations.
     * Logical file lengths stay separate from this +1200-byte capacity. */
    KI_BOOT_ARENA_TRACING(true);
    frontend.bank_bytes = 2351104;
    KI_BOOT_TRACE("08A: Before bank allocation", frontend.bank_bytes);
    frontend.bank = memalign(16, frontend.bank_bytes);
    assertf(frontend.bank, "Arena/UI phase bank reservation failed");
    KI_BOOT_AUDIO_AFTER_BANK(boot_audio_init());
    load_reserved_stage(&loop->stage, arena);
    KI_BOOT_TRACE("08S: Before workspace retain", 0);
    ki_n64_arena_retain_workspace(&loop->stage, &stage_workspace);

    KI_BOOT_ARENA_TRACING(false);
    frontend.records_scratch = CachedAddr(stage_workspace.image.buffer);
    frontend.ending_metadata_scratch = CachedAddr(stage_workspace.interpolated.buffer);
    frontend.media_scratch = CachedAddr(stage_workspace.half_pixels);
    frontend.media_scratch_bytes = KI_STAGE_MEDIA_SCRATCH_BYTES;
    debugf("STAGE_RESERVED bank=%u workspace=481024\n", frontend.bank_bytes);
}

static void boot_fighters(GameLoop *loop) {
    KI_BOOT_NOTE("09: Before fighters/HUD/effects");
    /* Keep the effects decoder's temporary buffer ahead of the four large
     * fighter caches. The HUD needs smaller allocations after those slots. */
    ki_hit_effects_init();
    ki_fighters_init();
    /* Decode the HUD in the boot workspace so its temporary bank cannot split
     * the heap space needed for the retained glyphs and combo bank. */
    ki_n64_hud_init(frontend.media_scratch, frontend.media_scratch_bytes);
    ki_n64_hud_combo_init(frontend.media_scratch, frontend.media_scratch_bytes);
    ki_n64_hud_set_combo_announcements(show_combo_announcements);
    ki_n64_ember_density_mode(cinder_ambient_half);
    debugf("CINDER_AMBIENT_MODE half=%u default=1 scope=type2_fixedslot_only\n",
           cinder_ambient_half);
    ki_n64_glow_mode(glacius_glow_on);
    debugf("GLAC_GLOW_MODE on=%u default=1 scope=projectile99_only\n", glacius_glow_on);
    KI_BOOT_NOTE("10: Before initial game reset");
    reset_arena_fight(&loop->stage, 0);
    original_cpu.initialized = false;
    KI_BOOT_NOTE("12: Before audio reset");
    KI_BOOT_AUDIO_TRACING(true);
    const uint8_t silent_music[4] = {0};
    ki_n64_audio_reset(silent_music);
    KI_BOOT_NOTE("13: Audio reset returned");
    KI_BOOT_AUDIO_TRACING(false);
}

static void boot_report_ready(const GameLoop *loop) {
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("READY ram=%d heap_used=%d heap_free=%d stage_bytes=%d fighter_bytes=%u "
           "stage_load_us=%u fighter_load_us=%u fighter_prepare_us=%u fighter_runs_bytes=%u "
           "hud_bytes=%u hit_effects_bytes=%u hit_effects_load_us=%u\n",
           get_memory_size(), heap.used, heap.free, loop->stage.flat.cache_bytes, ki_fighters_bytes,
           (unsigned)loop->stage.flat.metrics.load_us, ki_fighters_load_us, ki_fighters_prepare_us,
           ki_fighters_run_bytes, ki_hud_bytes, ki_hit_effects_bytes, ki_hit_effects_load_us);
}

static void boot_report_controls(void) {
    debugf("CONTROLS B=LP CL=MP CU/L=FP A=LK CD=MK CR/R=HK DPAD/STICK=movement UP=jump DOWN=crouch "
           "START=pause Z+A=hash Z+B=polygons Z+L=rock_RDP_HALF/FULL_on_Canyon_or_profile "
           "Z+R=deck_CPU/RDP_on_Canyon_or_demo Z+LEFT+R=walkdemo Z+DOWN=next_character "
           "Z+UP=previous_character_per_port Z+START=debug_menu Z+RIGHT+START=Catwalk "
           "Z+LEFT+START=cycle_arenas Z+RIGHT+R=current_arena_demo Z+CU=toggle_recovered_P2_CPU "
           "Z+CD=selection Z+CL=title_arcade Z+CD=selection_back "
           "UI_Z+A=toggle_periodic_pixel_capture\n");
}

static void boot_frontend(void) {
    KI_BOOT_NOTE("14: Before arcade front end");
    ki_n64_blood_mode(1);
    debugf("BLOOD_MODE mode=%u source=boot default_half=1\n", ki_n64_blood_mode_get());
    debugf("FIGHTER_SHADOWS enabled=%u source=boot default_on=1\n", ki_n64_fighter_shadows_get());
    if (KI_SESSION_ARCADE_OPENING) {
        ki_n64_frontend_boot(&frontend, characters);
    }
}

static void boot_services(void) {
    debugf("ARCADE_BOOT phase=%u mode=%u\n", frontend.session.phase, frontend.session.mode);
    ki_n64_crt_hud_load();
    ki_n64_player_settings_load();
    opt_settings_load();
    game.combat.easy_combo_breakers = ki_n64_easy_combo_breakers();
    game.combat.bug_fixes = ki_n64_bug_fixes();
    ki_n64_sc64_reload_init();
    ki_crash_rsp_session_tick = &frontend.session.ticks;
    ki_crash_log_init();
    if (ki_crash_cart_ready) {
        io_write(CART_ATTRACT_ADDRESS, 0);
    }
    KI_AUDIO_TRACE(init(CART_MOVIE_STATUS_PAGE, ki_crash_cart_ready));
}

static void start_loop(GameLoop *loop) {
    const uint64_t tick_denominator = (uint64_t)TICKS_PER_SECOND * 1000000;
    loop->clock.previous = loop->clock.last_frame_start = get_ticks();
    ki_io_pause_ticks = 0;
    loop->clock.tick_denominator = tick_denominator;
    loop->clock.catchup_quantum = (tick_denominator + TICK_RATE_UHZ - 1) / TICK_RATE_UHZ;
    loop->ui.ladder_scroll = -1;
    loop->ui.phase = ~0u;
    loop->last_vi = vi_count;
    loop->last_audio_tick = (unsigned)simulation->tick;
    loop->last_sched_frame = UINT32_MAX;
    loop->player_menu = (KiN64PlayerMenu){
        .practice = {.fighters = {KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE}, .auto_refresh = true},
        .practice_stage = KI1_STAGE_MOUNTAIN_TEMPLE,
        .practice_health = {100, 100},
    };
}

static void boot(GameLoop *loop) {
    boot_devices(loop);
    boot_arena_bank(loop);
    boot_fighters(loop);
    boot_report_ready(loop);
    KI_FINISHER_REPLAY_ARM(loop->emulator_log, &loop->stage);
    boot_report_controls();
    close_stage(loop);
    boot_frontend();
    KI_BOOT_NOTE("15: Before main game loop");
    boot_services();
    KI_SESSION_START(&loop->stage, &loop->stage_loaded, loop->usb_log);
    start_loop(loop);
}
