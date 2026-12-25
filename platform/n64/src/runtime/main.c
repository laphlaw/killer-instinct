/* Starts the N64 game and assembles its input, simulation, and rendering loop. */
#include "platform/n64/src/render/display/frame_color.h"
#include <asset.h>
#include "platform/n64/n64_error.h"
#include "platform/n64/src/frontend/media/arcade_opening.h"
#include "core/stages.h"
#include "runtime/combo_challenges.h"
#include <libdragon.h>
#include <usb.h>

#include <inttypes.h>
#include <malloc.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/combat/combat.h"
#include "core/effects/hit_effects.h"
#include "core/game/demo.h"
#include "core/render/hud.h"
#include "core/render_rows.h"
#include "core/simulation/simulation.h"

#include "platform/n64/src/arenas/arena_renderer.h"
#include "platform/n64/src/arenas/canyon/canyon_direct.h"
#include "platform/n64/src/arenas/canyon/canyon_sky.h"
#include "platform/n64/src/arenas/flat/background_controls.h"
#include "platform/n64/src/arenas/flat/packed_stage_draw.h"
#include "platform/n64/src/arenas/flat/stage_decode_rsp.h"
#include "platform/n64/src/arenas/layered/layered_object_source.h"
#include "platform/n64/src/arenas/playable_stages.h"
#include "platform/n64/src/arenas/projected/projected_rdp.h"
#include "platform/n64/src/arenas/special_stages.h"
#include "platform/n64/src/audio/audio.h"
#include "platform/n64/src/audio/ultra64_voice.h"
#include "platform/n64/src/frontend/menu_draw.h"
#include "platform/n64/src/audio/audio_handoff_trace.h"
#include "platform/n64/src/audio/audio_memory_policy.h"
#include "platform/n64/src/audio/boxing_gym_native_audio.h"
#include "platform/n64/src/diagnostics/boot_trace.h"
#include "platform/n64/src/diagnostics/crash_log.h"
#include "platform/n64/src/frontend/frontend.h"
#include "platform/n64/src/frontend/options/player_menu.h"
#include "practice_checkpoint.h"
#include "platform/n64/src/frontend/records_frontend.h"
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/io/cold_assets.h"
#include "platform/n64/src/io/sc64_reload.h"
#include "platform/n64/src/render/display/flat_display.h"
#include "platform/n64/src/render/effects/effect_options.h"
#include "platform/n64/src/render/fighters/fighter_runtime.h"
#include "platform/n64/src/render/display/surface_format.h"
#include "arcade_cpu.h"
#include "local_players.h"
#include "runtime.h"
#include "platform/n64/tests/native_frame_check.h"

#include "platform/n64/src/render/hud/hud_batch.h"
#include "platform/n64/src/diagnostics/profiling/stage_profile.h"

/* Verbose QA remains the default. A separate performance build retains one
 * compact timing/error observation per presentation and periodic full states. */
#include "session_hooks.h"
_Static_assert(KI_N64_TELEMETRY_PERIOD >= 1, "KI_N64_TELEMETRY_PERIOD must be positive");

#include "boot_policy.h"

/* Sections of the main loop, described in docs/code-layout.md. They share the state
 * above and below, so keep the include order. */
#include "platform/n64/src/runtime/loop/game_state.h"
#include "platform/n64/src/runtime/loop/opening_picture.inc"
#include "platform/n64/src/runtime/loop/loop_state.h"
#include "platform/n64/src/runtime/loop/background.inc"
#include "platform/n64/src/runtime/loop/practice.inc"
#include "platform/n64/src/runtime/loop/stage_session.inc"
#include "platform/n64/src/runtime/loop/debug_polygons.inc"
#include "platform/n64/src/runtime/loop/records_backdrop.inc"

#include "platform/n64/src/diagnostics/finisher_replay_driver.h"
#include "platform/n64/src/diagnostics/playthrough_log.h"

#include "platform/n64/src/frontend/options/optimization_controls_ui.h"
#include "platform/n64/src/frontend/options/optimization_telemetry.h"

#include "platform/n64/src/runtime/loop/tick_audio.inc"
#include "platform/n64/src/runtime/loop/fight_stage.inc"

#include "platform/n64/src/diagnostics/usb_log.h"
#include "platform/n64/src/diagnostics/cart_status.h"

#include "platform/n64/src/runtime/loop/practice_requests.inc"
#include "platform/n64/src/runtime/loop/combo_challenges.inc"
#include "platform/n64/src/runtime/loop/player_menu.inc"
#include "platform/n64/src/runtime/loop/debug_menu.inc"
#include "platform/n64/src/runtime/loop/debug_shortcuts.inc"
#include "platform/n64/src/runtime/loop/controllers.inc"
#include "platform/n64/src/runtime/loop/session_tick.inc"
#include "platform/n64/src/runtime/loop/fight_ticks.inc"
#include "platform/n64/src/runtime/loop/frontend_frame.inc"
#include "platform/n64/src/runtime/loop/fight_hud.inc"
#include "platform/n64/src/diagnostics/frame_telemetry.inc"
#include "platform/n64/src/runtime/loop/fight_frame.inc"
#include "platform/n64/src/runtime/loop/boot.inc"

#include "session_driver.h"

/* Synchronous asset I/O pauses the host timeline, not gameplay ticks.
 * Preserve the accumulator and every already-due simulation/audio tick. */
static void skip_load_time(GameLoop *loop) {
    LoopClock *clock = &loop->clock;
    if (ki_io_pause_ticks) {
        debugf("IO_CLOCK_PAUSE frame=%u us=%u debt_ticks=%llu\n", loop->frame_count,
               TIMER_MICROS(ki_io_pause_ticks),
               (unsigned long long)(clock->accumulator / clock->tick_denominator));
        clock->previous += ki_io_pause_ticks;
        ki_io_pause_ticks = 0;
    }
}

/* Private stage3 fight-only pacing experiment. Retain every due tick,
 * input poll and PCM sample. Service already-generated audio while
 * waiting for the next source tick; UI/ready paths stay unchanged. */
static void pace_mountain_temple(const GameLoop *loop) {
    if (arena == KI1_STAGE_MOUNTAIN_TEMPLE && !loop->practice.first_frame &&
        loop->player_menu.page == KI_PLAYER_CLOSED &&
        (!frontend.active || frontend.session.phase == KI_SESSION_FIGHT)) {
        while (clock_due(&loop->clock) < loop->clock.tick_denominator) {
            pump_game_audio();
        }
    }
}

static void start_frame_clock(GameLoop *loop, GameFrame *frame) {
    LoopClock *clock = &loop->clock;
    frame->start = get_ticks();
    frame->paused_at_start = options_open || loop->player_menu.page != KI_PLAYER_CLOSED;
    if (options_open || (frame->paused_at_start && !loop->player_menu.home)) {
        clock->previous = frame->start;
    }
    frame->interval_us = TIMER_MICROS(frame->start - clock->last_frame_start);
    clock->last_frame_start = frame->start;
    clock->accumulator += (frame->start - clock->previous) * TICK_RATE_UHZ;
    clock->previous = frame->start;
}

/* Keep the Extras menu responsive after synchronous asset loads.
 * During playback, retain elapsed time so every authored audio tick
 * runs on the wall clock even if video work runs past a deadline. */
static void clamp_extras_clock(LoopClock *clock) {
    const bool clamp = frontend.extras_open && !ki_n64_sound_test_playing(&frontend) &&
                       (!frontend.extras_playing || frontend.extras_transport.paused);
    if (clamp && clock->accumulator >= 3 * clock->tick_denominator) {
        clock->accumulator =
            2 * clock->tick_denominator + clock->accumulator % clock->tick_denominator;
    }
}

static void save_playthrough_log(GameLoop *loop) {
    flat_display_select(false);
    surface_t *saving = display_get();
    graphics_fill_screen(saving, graphics_make_color(0, 0, 0, 255));
    graphics_set_color(graphics_make_color(255, 255, 255, 255), 0);
    graphics_draw_text(saving, 32, 112, "Saving performance log...");
    flat_display_submit(saving);
    ++loop->frame_count;
    const uint64_t save_start = get_ticks();
    const bool saved = perf_save(false);
    debugf("PLAYTHROUGH_LOG saved=%u us=%u file=%s\n", saved,
           (unsigned)TIMER_MICROS(get_ticks() - save_start), perf_path);
    if (!saved) {
        saving = display_get();
        graphics_fill_screen(saving, graphics_make_color(0, 0, 0, 255));
        graphics_draw_text(saving, 16, 112, "Log save failed. Logging is off.");
        flat_display_submit(saving);
        ++loop->frame_count;
        wait_ms(1500);
    }
    loop->clock.previous = loop->clock.last_frame_start = get_ticks();
    loop->clock.accumulator = 0;
}

static void run_frame(GameLoop *loop) {
    GameFrame frame = {.early_scroll = ~0u};
    quiet_usb_log = false;
    ki_n64_sc64_reload_poll();
    KI_SESSION_BETWEEN_BOUTS(
        &loop->stage, &loop->stage_loaded, loop->frame_count,
        ((KiSessionClocks){&loop->last_audio_tick, &loop->last_vi, &loop->clock.previous,
                           &loop->clock.last_frame_start, &loop->clock.accumulator}),
        return);
    cart_live_status(loop->frame_count);
    skip_load_time(loop);
    KI_N64_SC64_RELOAD_SELFTEST(loop->frame_count);
    pace_mountain_temple(loop);
    start_frame_clock(loop, &frame);
    read_controllers(loop, &frame);
    if (!update_player_menu(loop, &frame)) {
        return;
    }
    if (!loop->combo.replay.challenge) {
        update_debug_menu(loop, &frame);
        run_debug_shortcuts(loop, &frame);
    }
    if (frontend.active) {
        queue_menu_input(&loop->input, &frame);
    }
    read_fight_input(loop, &frame);
    /* The SummerCart USB logger waits up to 100 ms for a host read.
     * Keep transition and on-demand diagnostics available. */
    quiet_usb_log = KI_SESSION_USB_QUIET(
        loop->usb_log &&
        (arena == KI1_STAGE_DESERT_ROOFTOP || arena == KI1_STAGE_CASTLE_ROOFTOP ||
         arena == KI1_STAGE_CHICAGO_ROOFTOP) &&
        !options_open && !frame.held[0].z && !frame.held[1].z &&
        (!frontend.active || frontend.session.phase == KI_SESSION_FIGHT));
    frontend.ui_audio_allowed = audio_enabled && !options_open;
    clamp_extras_clock(&loop->clock);
    if (!frame.pause_update) {
        run_due_ticks(loop, &frame);
    }
    pump_game_audio();
    ki_n64_eeprom_poll();
    ki_n64_frontend_records_poll(&frontend);
    ki_n64_player_settings_poll();
    opt_settings_poll();
    if (perf_capture && options_open) {
        perf_pause();
    }
    if (!options_open && !loop->practice.first_frame && perf_save_due(&frontend.session)) {
        mix_warehouse_audio();
        save_playthrough_log(loop);
        return;
    }
    ki_n64_crt_hud_poll(options_open || loop->player_menu.page != KI_PLAYER_CLOSED);
    if (options_open) {
        opt_settings_report(&loop->stage, loop->stage_loaded, loop->frame_count,
                            (uint32_t)frame.start, !frame.options_was_open);
    }
    KI_SESSION_FRAME_READY({
        mix_warehouse_audio();
        return;
    });
    frame.cpu_us = TIMER_MICROS(get_ticks() - frame.start - frame.early_stage_ticks);
    if (!frame.pause_update) {
        report_schedule(loop);
    }
    if (ki_n64_frontend_ui(&frontend)) {
        mix_warehouse_audio();
        run_frontend_frame(loop, &frame);
        return;
    }
    loop->ui.opening.active = false;
    run_fight_frame(loop, &frame);
}

/* The direct-mapped data cache makes the stack compete with whatever data shares its lines.
 * Running the loop 1,432 bytes higher cost the rooftops, Canyon and Coliseum up to 0.5 ms a
 * frame in Ares, so ticks and drawing keep the depth they have been measured at. */
enum { LOOP_STACK_DEPTH = 3712 };

int main(void) {
    KI_BOOT_BEGIN();
    GameLoop loop = {.stage_loaded = true};
    boot(&loop);
    const size_t depth = (char *)__builtin_dwarf_cfa() - (char *)__builtin_frame_address(0);
    char *volatile unused =
        __builtin_alloca(depth < LOOP_STACK_DEPTH ? LOOP_STACK_DEPTH - depth : 0);
    (void)unused;
    for (;;) {
        run_frame(&loop);
    }
}
