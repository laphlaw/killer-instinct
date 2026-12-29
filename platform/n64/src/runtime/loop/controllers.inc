/* Both controllers, once a frame. */

#define KI_N64_CONTROLLER_ATTACKS ki_n64_player_attacks
#include "platform/n64/src/runtime/controller_input.h"

static unsigned poll_frame_controllers(joypad_buttons_t held[2], joypad_buttons_t edge[2],
                                       bool practice_shortcuts, bool session_debug_menu) {
    joypad_poll();
    for (unsigned port = 0; port < 2; ++port) {
        joypad_port_t id = port == 0 ? JOYPAD_PORT_1 : JOYPAD_PORT_2;
        joypad_inputs_t raw = KI_SESSION_RAW_INPUT(joypad_get_inputs(id));
        held[port] = raw.btn;
        edge[port] = KI_SESSION_PRESSED(joypad_get_buttons_pressed(id));
        const bool debug_chord = session_debug_menu && held[port].z && edge[port].start &&
                                 !held[port].d_left && !held[port].d_right;
        if (!practice_shortcuts && !debug_chord) {
            held[port].z = false;
            if (!frontend.active || (frontend.session.phase != KI_SESSION_CREDITS &&
                                     frontend.session.phase != KI_SESSION_TITLE)) {
                edge[port].z = false;
            }
        }
        controller_poll_aliases(port, raw, &held[port], &edge[port]);
    }
    unsigned connected = (joypad_is_connected(JOYPAD_PORT_1) ? 1u : 0u) |
                         (joypad_is_connected(JOYPAD_PORT_2) ? 2u : 0u);
    static unsigned previous = ~0u;
    if (connected != previous) {
        previous = connected;
        debugf("CONTROLLERS connected=%u\n", connected);
    }
    return connected;
}

static void merge_player_edges(GameFrame *frame) {
    for (unsigned p = 0; p < 2; ++p) {
        if (!(frame->connected_mask & (1u << p))) {
            continue;
        }
        if (frame->held[p].z) {
            frame->debug_start |=
                frame->edge[p].start && !frame->held[p].d_left && !frame->held[p].d_right;
        } else {
            frame->player_edge.a |= frame->edge[p].a;
            frame->player_edge.b |= frame->edge[p].b;
            frame->player_edge.start |= frame->edge[p].start;
            frame->player_edge.d_up |= frame->edge[p].d_up;
            frame->player_edge.d_down |= frame->edge[p].d_down;
            frame->player_edge.d_left |= frame->edge[p].d_left;
            frame->player_edge.d_right |= frame->edge[p].d_right;
            frame->player_edge.l |= frame->edge[p].l;
            frame->player_edge.r |= frame->edge[p].r;
            /* Configure controller binds any of the eight attack buttons. */
            frame->player_edge.c_up |= frame->edge[p].c_up;
            frame->player_edge.c_down |= frame->edge[p].c_down;
            frame->player_edge.c_left |= frame->edge[p].c_left;
            frame->player_edge.c_right |= frame->edge[p].c_right;
        }
    }
}

static void read_controllers(GameLoop *loop, GameFrame *frame) {
    const bool menu_closed = loop->player_menu.page == KI_PLAYER_CLOSED;
    frame->can_pause =
        loop->stage_loaded && (!frontend.active || frontend.session.phase == KI_SESSION_FIGHT ||
                               frontend.session.phase == KI_SESSION_READY);
    const bool session_debug_menu = frame->can_pause && menu_closed && frontend.active;
    frame->connected_mask = poll_frame_controllers(
        frame->held, frame->edge, loop->player_menu.practice.active, session_debug_menu);
    KI_SESSION_CONTROLLERS(frame->held, frame->edge, &frame->connected_mask, loop->frame_count,
                           (unsigned)simulation->tick);
    if (loop->practice.first_frame) {
        /* Consume presses made during the load before polling the fight. */
        memset(frame->held, 0, sizeof frame->held);
        memset(frame->edge, 0, sizeof frame->edge);
        loop->clock.accumulator = 0;
    }
    frame->physical_starts = (!frame->held[0].z && frame->edge[0].start ? 1u : 0u) |
                             (!frame->held[1].z && frame->edge[1].start ? 2u : 0u);
    frame->local_join = menu_closed && !options_open && frontend.active &&
                        ki_n64_local_join_edge(&local_players, &frontend.session,
                                               frame->connected_mask, frame->physical_starts);
    merge_player_edges(frame);
}

static void queue_menu_input(LoopInput *input, const GameFrame *frame) {
    bool version_pressed = false;
    for (unsigned p = 0; p < 2; ++p) {
        version_pressed |= (frame->connected_mask & (1u << p)) && frame->edge[p].z;
        if ((frame->connected_mask & (1u << p)) && !frame->held[p].z) {
            input->menu_edges[p] |= controller_word(p, frame->held[p]);
            input->menu_confirm |= frame->edge[p].start;
            input->menu_back |= frontend.session.phase == KI_SESSION_CREDITS && frame->edge[p].z;
            /* Physical ownership is retained through the next session tick. */
            input->menu_starts |= frame->edge[p].start ? (1u << p) : 0;
        }
    }
    if (version_pressed && frontend.session.home_attract &&
        frontend.session.phase == KI_SESSION_TITLE && !frontend.title_scores_open &&
        !frontend.extras_open && !options_open) {
        frontend.title_version = frontend.title_version ? NULL : "v" KI_VERSION;
        frontend.session.idle_ticks = 0;
    }
}

static void read_fight_input(GameLoop *loop, GameFrame *frame) {
    LoopInput *input = &loop->input;
    for (unsigned p = 0; p < 2; ++p) {
        frame->input[p] = controller_input(p, frame->held[p]);
        if (input->resume_blocked[p]) {
            if (attack_buttons(frame->held[p])) {
                frame->input[p].attacks = frame->input[p].pressed_attacks = 0;
            } else if (!loop->practice.first_frame) {
                input->resume_blocked[p] = false;
            }
        }
        input->attacks[p] |= frame->input[p].pressed_attacks;
        input->up[p] |= frame->input[p].pressed_up;
        if (frame->held[p].z) {
            input->attacks[p] = 0;
        }
    }
}
