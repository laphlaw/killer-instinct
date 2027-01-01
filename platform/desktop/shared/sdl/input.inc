/* Same physical six-button layout as the accepted Mac host. SDL supplies the
 * platform-neutral controller, including Steam Input's virtual gamepad. */
static bool padBack[2];
static unsigned padMenuHeld[2], padSuppressed[2], padCaptureHeld[2];

static KiPadStyle padStyle(SDL_GameController *g) {
    switch (g ? SDL_GameControllerGetType(g) : SDL_CONTROLLER_TYPE_UNKNOWN) {
    case SDL_CONTROLLER_TYPE_PS3:
    case SDL_CONTROLLER_TYPE_PS4:
#if SDL_VERSION_ATLEAST(2, 0, 14)
    case SDL_CONTROLLER_TYPE_PS5:
#endif
        return KI_PAD_STYLE_PLAYSTATION;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
        return KI_PAD_STYLE_NINTENDO;
    default:
        return KI_PAD_STYLE_XBOX;
    }
}

const char *ki_desktop_host_pad_name(unsigned player, unsigned input) {
    return ki_pad_input_name(padStyle(player < 2 ? pads[player] : NULL), input);
}

/* The assignable inputs held on a pad, one bit per KiPadInput. */
static unsigned padInputs(SDL_GameController *g) {
    static const SDL_GameControllerButton buttons[KI_PAD_INPUTS] = {
        [KI_PAD_A] = SDL_CONTROLLER_BUTTON_A,
        [KI_PAD_B] = SDL_CONTROLLER_BUTTON_B,
        [KI_PAD_X] = SDL_CONTROLLER_BUTTON_X,
        [KI_PAD_Y] = SDL_CONTROLLER_BUTTON_Y,
        [KI_PAD_RB] = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
        [KI_PAD_LT] = SDL_CONTROLLER_BUTTON_INVALID,
        [KI_PAD_RT] = SDL_CONTROLLER_BUTTON_INVALID,
        [KI_PAD_LS] = SDL_CONTROLLER_BUTTON_LEFTSTICK,
        [KI_PAD_RS] = SDL_CONTROLLER_BUTTON_RIGHTSTICK,
        [KI_PAD_UP] = SDL_CONTROLLER_BUTTON_DPAD_UP,
        [KI_PAD_DOWN] = SDL_CONTROLLER_BUTTON_DPAD_DOWN,
        [KI_PAD_LEFT] = SDL_CONTROLLER_BUTTON_DPAD_LEFT,
        [KI_PAD_RIGHT] = SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    };
    unsigned held = 0;
    for (unsigned i = 0; i < KI_PAD_INPUTS; ++i) {
        if (buttons[i] != SDL_CONTROLLER_BUTTON_INVALID &&
            SDL_GameControllerGetButton(g, buttons[i])) {
            held |= 1u << i;
        }
    }
    if (SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 13107) {
        held |= 1u << KI_PAD_LT;
    }
    if (SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 13107) {
        held |= 1u << KI_PAD_RT;
    }
    return held;
}

/* The menu buttons: D-pad, then A to select and B to go back. */
static unsigned padMenuMask(SDL_GameController *g) {
    return (SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_DPAD_UP) ? 1 : 0) |
           (SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_DPAD_DOWN) ? 2 : 0) |
           (SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_DPAD_LEFT) ? 4 : 0) |
           (SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) ? 8 : 0) |
           (SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_A) ? 16 : 0) |
           (SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_B) ? 32 : 0) |
           (SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 13107
                ? 1u << KI_MENU_DETAILS
                : 0) |
           (SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_LEFTSHOULDER)
                ? 1u << KI_MENU_PREVIOUS_PAGE
                : 0) |
           (SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
                ? 1u << KI_MENU_NEXT_PAGE
                : 0);
}

/* While Configure Controls waits, a new press is assigned and Start cancels.
 * Every button stays consumed through its release. Returns true while waiting
 * or on the poll that ends the wait. */
static bool padCapture(unsigned p, SDL_GameController *g, bool start) {
    unsigned inputs = padInputs(g), pressed = inputs & ~padCaptureHeld[p];
    padCaptureHeld[p] = inputs;
    if (!ki_desktop_menu_capturing()) {
        return false;
    }
    if (start && !padReset[p]) {
        ki_desktop_menu_capture_cancel();
    } else if (pressed) {
        unsigned input = 0;
        while (!(pressed & (1u << input))) {
            ++input;
        }
        ki_desktop_menu_capture_pad(input);
    }
    padMenuHeld[p] = padMenuMask(g);
    padReset[p] = start;
    padBack[p] = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_BACK);
    padSuppressed[p] = 1023;
    ki_desktop.held[p] = ki_desktop.previous[p] = ki_desktop.edges[p] = 0;
    return true;
}

void ki_desktop_clear_menu_input(void) {
    ki_desktop_clear_input();
    ki_desktop.startRequested = ki_desktop.backRequested = false;
    for (unsigned p = 0; p < 2; ++p) {
        padSuppressed[p] = pads[p] ? 1023 : 0;
        padReset[p] = pads[p] && SDL_GameControllerGetButton(pads[p], SDL_CONTROLLER_BUTTON_START);
        padBack[p] = pads[p] && SDL_GameControllerGetButton(pads[p], SDL_CONTROLLER_BUTTON_BACK);
    }
}

/* Closes disconnected pads and opens new controllers in free player slots. */
static void connectPads(void) {
    for (unsigned p = 0; p < 2; ++p) {
        if (pads[p] && !SDL_GameControllerGetAttached(pads[p])) {
            fprintf(stderr, "LINUX_CONTROLLER disconnected player=%u\n", p + 1);
            SDL_GameControllerClose(pads[p]);
            pads[p] = NULL;
            padReset[p] = padBack[p] = false;
            padMenuHeld[p] = padSuppressed[p] = 0;
        }
    }
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (!SDL_IsGameController(i)) {
            continue;
        }
        SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(i);
        if ((pads[0] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[0])) == id) ||
            (pads[1] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[1])) == id)) {
            continue;
        }
        for (unsigned p = 0; p < 2; ++p) {
            if (!pads[p]) {
                pads[p] = SDL_GameControllerOpen(i);
                if (pads[p]) {
                    fprintf(stderr, "LINUX_CONTROLLER connected player=%u name=%s instance=%d\n",
                            p + 1, SDL_GameControllerName(pads[p]), id);
                }
                break;
            }
        }
    }
}

/* A pad drives the menu or the title. Its buttons stay consumed through release. */
static void padMenuInput(unsigned p, SDL_GameController *g, bool start, bool openedOrClosed,
                         bool title) {
    unsigned mask = padMenuMask(g);
    unsigned pressed = mask & ~padMenuHeld[p];
    padMenuHeld[p] = mask;
    pressed |= ki_desktop_menu_repeat(p, mask, pressed);
    if (title) {
        static const KiDesktopTitleCommand commands[] = {KI_TITLE_UP,     KI_TITLE_DOWN,
                                                         KI_TITLE_LEFT,   KI_TITLE_RIGHT,
                                                         KI_TITLE_SELECT, KI_TITLE_BACK};
        if (start && !padReset[p]) {
            pressed |= 16;
        }
        for (unsigned b = 0; b < 6; ++b) {
            if (!(pressed & (1u << b))) {
                continue;
            }
            ki_desktop_menu_title_action(ki_desktop_title_command(commands[b], p));
            break;
        }
        if (SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_BACK) && !padBack[p]) {
            ki_session_cabinet_input(&ki_desktop.session, 1u << p, 0);
        }
    } else if (!openedOrClosed && (pressed & (1u << KI_MENU_DETAILS))) {
        ki_desktop_menu_command(KI_MENU_DETAILS);
    } else if (!openedOrClosed && (pressed & (1u << KI_MENU_PREVIOUS_PAGE))) {
        ki_desktop_menu_command(KI_MENU_PREVIOUS_PAGE);
    } else if (!openedOrClosed && (pressed & (1u << KI_MENU_NEXT_PAGE))) {
        ki_desktop_menu_command(KI_MENU_NEXT_PAGE);
    } else if (!openedOrClosed) {
        for (unsigned b = 0; b < 6; ++b) {
            if (!(pressed & (1u << b))) {
                continue;
            }
            ki_desktop_menu_command((KiMenuCommand)b);
            break;
        }
    }
    /* Menu buttons stay consumed through release. */
    padReset[p] = start;
    padBack[p] = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_BACK);
    padSuppressed[p] = 1023;
    ki_desktop.held[p] = ki_desktop.previous[p] = ki_desktop.edges[p] = 0;
}

/* The fight controls: the left stick always moves, and the player's assigned
 * inputs add directions and attacks. */
static unsigned padFightControls(unsigned p, SDL_GameController *g) {
    int x = SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_LEFTX),
        y = SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_LEFTY);
    unsigned value =
        (x < -13107 ? 1 : 0) | (x > 13107 ? 2 : 0) | (y < -13107 ? 4 : 0) | (y > 13107 ? 8 : 0);
    return value | ki_controls_pad(&ki_desktop.controls, p, padInputs(g));
}

/* Back leaves the picker, inserts a cabinet coin, leaves selection or asks to go back. */
static void padBackPressed(unsigned p) {
    if (ki_desktop.localPicker) {
        if (p == 0) {
            ki_desktop.backRequested = true;
        }
    } else if (ki_desktop.session.cabinet) {
        ki_session_cabinet_input(&ki_desktop.session, 1u << p, 0);
        ki_desktop.paused = false;
    } else if (ki_desktop.options.sessionEnabled && ki_desktop.session.phase == KI_SESSION_SELECT) {
        ki_desktop_select_arcade(false);
    } else if (ki_desktop.options.sessionEnabled) {
        ki_desktop.backRequested = true;
        ki_desktop.paused = false;
    }
}

/* Start picks, restarts, starts a session or pauses, by context. */
static void padStartPressed(unsigned p) {
    if (ki_desktop.localPicker) {
        if (p == 0) {
            ki_desktop.startRequested = true;
        }
    } else if ((ki_desktop_is_arcade() || ki_desktop_cabinet_demo()) &&
               ki_desktop_current_cpu()->stopped) {
        ki_desktop_restart_arcade();
    } else if (ki_desktop.session.phase == KI_SESSION_VERSUS_CONTINUE ||
               (ki_desktop.session.cabinet && ki_desktop.session.phase != KI_SESSION_FIGHT)) {
        ki_desktop_request_session_start(p);
        ki_desktop.paused = false;
    } else if (ki_desktop.options.sessionEnabled && ki_session_attract(&ki_desktop.session)) {
        ki_desktop.backRequested = true;
        ki_desktop.paused = false;
    } else if (ki_desktop.options.sessionEnabled && ki_desktop.session.phase == KI_SESSION_FIGHT) {
        ki_desktop.paused = !ki_desktop.paused;
    } else if (ki_desktop.options.sessionEnabled) {
        ki_desktop_request_session_start(p);
    } else {
        ki_desktop_reset_from_input();
    }
}

static void sampleInput(void) {
    connectPads();
    for (unsigned p = 0; p < 2; ++p) {
        unsigned value = ki_desktop_keyboard(p);
        if (p == 0 &&
            (ki_desktop.localPicker || (ki_desktop.options.sessionEnabled &&
                                        ki_desktop.session.phase == KI_SESSION_INITIALS))) {
            value |= ki_sdl_config.initialsArrows(ki_desktop.keys);
        }
        SDL_GameController *g = pads[p];
        bool start = g && SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_START);
        ki_desktop.controllerStart[p] = start;
        if (g) {
            if (padCapture(p, g, start)) {
                continue;
            }
            bool credits = ki_desktop.options.sessionEnabled &&
                           ki_desktop.session.phase == KI_SESSION_CREDITS &&
                           !ki_desktop_menu_active();
            /* Trying a combo, as on the N64: Start goes back to the combo list and
             * Back restarts the attempt. */
            if (p == 0 && ki_desktop_combo_replay() && !ki_desktop_combo_watching()) {
                const bool back = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_BACK);
                const bool pressed = back && !padBack[p];
                padBack[p] = back;
                if (pressed) {
                    ki_desktop_reset_from_input();
                    continue;
                }
                if (start && !padReset[p]) {
                    padReset[p] = start;
                    ki_desktop_menu_toggle(p);
                    continue;
                }
            }
            bool openedOrClosed = !credits && start && !padReset[p] && ki_desktop_menu_can_pause(p);
            if (openedOrClosed) {
                ki_desktop_menu_toggle(p);
            }
            bool title = !ki_desktop_menu_active() && !openedOrClosed && ki_desktop_title_active();
            if (ki_desktop_menu_active() || openedOrClosed || title) {
                padMenuInput(p, g, start, openedOrClosed, title);
                continue;
            }
            padMenuHeld[p] = 0;
            value |= padFightControls(p, g);
            bool back = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_BACK);
            if (!credits && back && !padBack[p]) {
                padBackPressed(p);
            }
            padBack[p] = back;
            if (!credits && start && !padReset[p]) {
                padStartPressed(p);
            }
            padReset[p] = start;
        }
        padSuppressed[p] &= value;
        value &= ~padSuppressed[p];
        ki_desktop.edges[p] |= value & ~ki_desktop.previous[p];
        ki_desktop.held[p] = ki_desktop.previous[p] = value;
    }
}
