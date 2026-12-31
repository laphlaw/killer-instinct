/* Runs the Linux and Windows SDL event loop and presents the game framebuffer. */
#include "host.h"
#include "platform/desktop/shared/runtime.h"
#include "platform/desktop/shared/menu.h"
#include "platform/desktop/shared/tick_budget.h"
#include "runtime/fmv_viewer.h"
#include "ki_platform.h"

static SDL_GameController *pads[2];
static bool padReset[2];
static SDL_Window *hostWindow;

#include "input.inc"

void ki_desktop_host_default_keys(unsigned keys[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS]) {
    memcpy(keys, ki_sdl_config.keyboardMap, sizeof(unsigned[2][10]));
}

const char *ki_desktop_host_key_name(unsigned key) {
    if (key >= SDL_NUM_SCANCODES) {
        return "None";
    }
    const char *name = SDL_GetScancodeName((SDL_Scancode)key);
    return name && *name ? name : "Unknown";
}

/* Keys the window keeps for menus, pausing and cabinet coins. */
static bool reservedKey(SDL_Scancode k) {
    switch (k) {
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_TAB:
    case SDL_SCANCODE_SPACE:
    case SDL_SCANCODE_PERIOD:
    case SDL_SCANCODE_GRAVE:
    case SDL_SCANCODE_1:
    case SDL_SCANCODE_2:
    case SDL_SCANCODE_F2:
    case SDL_SCANCODE_F10:
    case SDL_SCANCODE_F11:
    case SDL_SCANCODE_F12:
        return true;
    default:
        return false;
    }
}

const char *ki_desktop_host_label(void) {
    return ki_sdl_config.label;
}

void ki_desktop_host_toggle_fullscreen(void) {
    bool fullscreen = SDL_GetWindowFlags(hostWindow) & SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_SetWindowFullscreen(hostWindow, fullscreen ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
}

static const char *diagnosticsPath(void) {
    const char *directory = ki_diagnostics_directory();
    return directory ? directory : ki_desktop.options.aiTracePath;
}

bool ki_desktop_host_has_logs(void) {
    return diagnosticsPath() != NULL;
}

void ki_desktop_host_open_logs(void) {
    const char *path = diagnosticsPath();
    if (!path) {
        return;
    }
    if (ki_desktop.options.aiTrace) {
        fflush(ki_desktop.options.aiTrace);
    }

    size_t capacity = 9 + strlen(path) * 3;
    char *uri = malloc(capacity);
    if (!uri) {
        return;
    }
    size_t length = (size_t)snprintf(uri, capacity, "%s", path[0] == '/' ? "file://" : "file:///");
    for (const unsigned char *c = (const unsigned char *)path; *c; ++c) {
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
            *c == '/' || *c == ':' || *c == '.' || *c == '-' || *c == '_') {
            uri[length++] = (char)*c;
        } else if (*c == '\\') {
            uri[length++] = '/';
        } else {
            length += (size_t)snprintf(uri + length, capacity - length, "%%%02X", *c);
        }
    }
    uri[length] = '\0';
    SDL_OpenURL(uri);
    free(uri);
}

static void menuKeydown(SDL_Scancode k) {
    if (k == SDL_SCANCODE_Z) {
        ki_desktop_menu_command(KI_MENU_DETAILS);
        return;
    }
    if (ki_desktop_fmv_playing() && (k == SDL_SCANCODE_SPACE || k == SDL_SCANCODE_L)) {
        ki_desktop_menu_command(k == SDL_SCANCODE_SPACE ? KI_MENU_SELECT : KI_MENU_LOOP);
        return;
    }
    switch (ki_sdl_config.menuKey(k)) {
    case SDL_SCANCODE_UP:
        ki_desktop_menu_command(KI_MENU_UP);
        break;
    case SDL_SCANCODE_DOWN:
        ki_desktop_menu_command(KI_MENU_DOWN);
        break;
    case SDL_SCANCODE_LEFT:
        ki_desktop_menu_command(KI_MENU_LEFT);
        break;
    case SDL_SCANCODE_RIGHT:
        ki_desktop_menu_command(KI_MENU_RIGHT);
        break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        ki_desktop_menu_command(KI_MENU_SELECT);
        break;
    case SDL_SCANCODE_ESCAPE:
        ki_desktop_menu_command(KI_MENU_BACK);
        break;
    default:
        break;
    }
}

static void pickerKeydown(SDL_Scancode k) {
    if (k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER) {
        ki_desktop.startRequested = true;
    } else if (k == SDL_SCANCODE_ESCAPE) {
        ki_desktop.backRequested = true;
    } else {
        int code = ki_sdl_config.keycode(k);
        if (code >= 0) {
            ki_desktop.keys[code] = true;
        }
    }
}

/* Keys on the title. False for the cabinet coin switches, which pass on. */
static bool titleKeydown(SDL_Scancode k) {
    unsigned player = !!(SDL_GetModState() & KMOD_SHIFT);
    switch (ki_sdl_config.menuKey(k)) {
    case SDL_SCANCODE_UP:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_UP, player));
        return true;
    case SDL_SCANCODE_DOWN:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_DOWN, player));
        return true;
    case SDL_SCANCODE_LEFT:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_LEFT, player));
        return true;
    case SDL_SCANCODE_RIGHT:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_RIGHT, player));
        return true;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_SELECT, player));
        return true;
    case SDL_SCANCODE_ESCAPE:
        ki_desktop_menu_title_action(ki_desktop_title_command(KI_TITLE_BACK, player));
        return true;
    case SDL_SCANCODE_1:
    case SDL_SCANCODE_2:
        return false; /* Cabinet coin switches. */
    default:
        return true;
    }
}

/* Keys during play: start or restart, back, pause, single step, boxes, or a
 * player key. */
static void gameKeydown(SDL_Scancode k) {
    if (k == SDL_SCANCODE_RETURN) {
        if (ki_desktop_is_arcade() && ki_desktop.arcadeCpu.stopped) {
            ki_desktop_restart_arcade();
        } else if (ki_desktop.options.sessionEnabled) {
            ki_desktop_request_session_start(!!(SDL_GetModState() & KMOD_SHIFT));
        } else {
            ki_desktop.options.demo = false;
            ki_desktop_reset_from_input();
        }
    } else if (k == SDL_SCANCODE_ESCAPE && ki_desktop.options.sessionEnabled) {
        if (ki_desktop_is_arcade() && ki_desktop.arcadeCpu.stopped) {
            ki_desktop_return_to_arcade(KI_SESSION_SELECT);
        } else {
            ki_desktop.backRequested = true;
            ki_desktop.paused = false;
        }
    } else if (k == SDL_SCANCODE_SPACE &&
               (!ki_desktop.options.sessionEnabled || ki_desktop_is_arcade() ||
                ki_desktop.session.phase == KI_SESSION_FIGHT)) {
        ki_desktop.paused = !ki_desktop.paused;
    } else if (k == SDL_SCANCODE_PERIOD && ki_desktop.paused) {
        sampleInput();
        ki_desktop_tick();
        ki_desktop_render();
    } else if (k == SDL_SCANCODE_GRAVE) {
        ki_desktop.boxes = !ki_desktop.boxes;
        ki_desktop_render();
    } else {
        int code = ki_sdl_config.keycode(k);
        if (code >= 0) {
            ki_desktop.keys[code] = true;
        }
    }
}

static void keydown(SDL_Scancode k) {
    if (ki_desktop_menu_capturing()) {
        if (k == SDL_SCANCODE_ESCAPE) {
            ki_desktop_menu_capture_cancel();
        } else if (!reservedKey(k) && ki_sdl_config.keycode(k) >= 0) {
            ki_desktop_menu_capture_key((unsigned)k);
        }
        return;
    }
    if (!ki_desktop_combo_watching() && ki_desktop_combo_replay()) {
        if (k == SDL_SCANCODE_ESCAPE) {
            ki_desktop_menu_toggle(0);
            return;
        }
        if (k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER) {
            ki_desktop_reset_from_input();
            return;
        }
    }
    if (k == SDL_SCANCODE_F12) {
        ki_desktop_menu_debug();
        return;
    }
    if (k == SDL_SCANCODE_TAB || k == SDL_SCANCODE_F2) {
        ki_desktop_menu_toggle(!!(SDL_GetModState() & KMOD_SHIFT));
        return;
    }
    if (ki_desktop_menu_active()) {
        menuKeydown(k);
        return;
    }
    if (ki_desktop.localPicker) {
        pickerKeydown(k);
        return;
    }
    if (ki_desktop.options.sessionEnabled && ki_desktop.session.phase == KI_SESSION_CREDITS) {
        ki_desktop.backRequested = true;
        ki_desktop.paused = false;
        return;
    }
    if (ki_desktop_title_active() && titleKeydown(k)) {
        return;
    }
    if (k == SDL_SCANCODE_RETURN && ki_desktop_menu_can_pause(!!(SDL_GetModState() & KMOD_SHIFT))) {
        ki_desktop_menu_toggle(!!(SDL_GetModState() & KMOD_SHIFT));
        return;
    }
    if (ki_desktop.session.cabinet && (k == SDL_SCANCODE_1 || k == SDL_SCANCODE_2)) {
        ki_session_cabinet_input(&ki_desktop.session, k == SDL_SCANCODE_1 ? 1 : 2, 0);
        ki_desktop.paused = false;
        return;
    }
    if ((ki_desktop.session.cabinet || ki_desktop.session.phase == KI_SESSION_VERSUS_CONTINUE) &&
        k == SDL_SCANCODE_RETURN) {
        if (ki_desktop_is_arcade() && ki_desktop_current_cpu()->stopped) {
            ki_desktop_restart_arcade();
        } else {
            ki_desktop_request_session_start(!!(SDL_GetModState() & KMOD_SHIFT));
        }
        ki_desktop.paused = false;
        return;
    }
    if (ki_desktop.options.sessionEnabled && !ki_desktop.session.cabinet &&
        ki_session_attract(&ki_desktop.session)) {
        ki_desktop.backRequested = true;
        ki_desktop.paused = false;
        return;
    }
    gameKeydown(k);
}

/* The renderer and the texture each frame is copied into. */
typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    unsigned textureWidth, textureHeight;
    /* Menus, drawn at the window's resolution over the game image. */
    SDL_Texture *overlay;
    unsigned overlayWidth, overlayHeight;
    uint8_t *overlayPixels;
} HostView;

static int openView(HostView *view) {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    view->window = SDL_CreateWindow(ki_sdl_config.windowTitle, SDL_WINDOWPOS_CENTERED,
                                    SDL_WINDOWPOS_CENTERED, 960, 720, ki_sdl_config.windowFlags);
    hostWindow = view->window;
    if (!view->window) {
        fprintf(stderr, "SDL window: %s\n", SDL_GetError());
        return 2;
    }
    view->renderer =
        SDL_CreateRenderer(view->window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!view->renderer) {
        view->renderer = SDL_CreateRenderer(view->window, -1, SDL_RENDERER_SOFTWARE);
    }
    view->texture =
        view->renderer
            ? SDL_CreateTexture(view->renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                ki_desktop.imageWidth, ki_desktop.imageHeight)
            : NULL;
    view->textureWidth = ki_desktop.imageWidth;
    view->textureHeight = ki_desktop.imageHeight;
    if (!view->texture) {
        fprintf(stderr, "SDL renderer: %s\n", SDL_GetError());
        return 2;
    }
    SDL_RenderSetLogicalSize(view->renderer, 320, 240);
    SDL_ShowCursor(SDL_DISABLE);
    SDL_RendererInfo info;
    SDL_GetRendererInfo(view->renderer, &info);
    fprintf(stderr, "%s_HOST video=%s renderer=%s audio=%s cadence=%.12f logical=320x240\n",
            ki_sdl_config.label, SDL_GetCurrentVideoDriver(), info.name,
            SDL_GetCurrentAudioDriver(), KI_ARCADE_HZ);
    return 0;
}

/* Handles the queued events. Returns true when the window should close. */
static bool pollEvents(bool *focused, bool *interrupted) {
    bool quit = false;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) {
            quit = true;
        } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            ki_desktop_menu_click(e.button.x, e.button.y);
        } else if (e.type == SDL_MOUSEWHEEL && ki_desktop_menu_active() && e.wheel.y &&
                   !ki_desktop_fmv_playing()) {
            ki_desktop_menu_command(e.wheel.y > 0 ? KI_MENU_UP : KI_MENU_DOWN);
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN && ki_desktop.options.sessionEnabled &&
                   ki_desktop.session.phase == KI_SESSION_CREDITS && !ki_desktop_menu_active()) {
            ki_desktop.backRequested = true;
            ki_desktop.paused = false;
        } else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (ki_desktop_menu_capturing()) {
                keydown(e.key.keysym.scancode);
            } else if (e.key.keysym.scancode == SDL_SCANCODE_F10) {
                quit = true;
            } else if (e.key.keysym.scancode == SDL_SCANCODE_F11) {
                ki_desktop_host_toggle_fullscreen();
            } else {
                keydown(e.key.keysym.scancode);
            }
        } else if (e.type == SDL_KEYDOWN && ki_desktop_menu_active() &&
                   !ki_desktop_menu_capturing() && !ki_desktop_fmv_playing() &&
                   !ki_desktop_combo_watching()) {
            /* A held arrow key scrolls; every other key acts once. */
            const SDL_Scancode k = ki_sdl_config.menuKey(e.key.keysym.scancode);
            if (k == SDL_SCANCODE_UP || k == SDL_SCANCODE_DOWN) {
                menuKeydown(e.key.keysym.scancode);
            }
        } else if (e.type == SDL_KEYUP) {
            int code = ki_sdl_config.keycode(e.key.keysym.scancode);
            if (code >= 0) {
                ki_desktop.keys[code] = false;
            }
        } else if (e.type == SDL_WINDOWEVENT) {
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                *focused = false;
                *interrupted = !ki_desktop.options.windowTest;
                ki_desktop_clear_input();
            } else if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                *focused = true;
            }
        }
    }
    return quit;
}

/* Left and right held on the keyboard or a pad while a movie plays. */
static unsigned fmvHeld(void) {
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    unsigned held = ((padMenuHeld[0] | padMenuHeld[1]) >> KI_MENU_LEFT) & KI_FMV_HOLD_HORIZONTAL;
    if (keys[SDL_SCANCODE_LEFT] ||
        (keys[SDL_SCANCODE_A] && ki_sdl_config.menuKey(SDL_SCANCODE_A) == SDL_SCANCODE_LEFT)) {
        held |= KI_FMV_HOLD_LEFT;
    }
    if (keys[SDL_SCANCODE_RIGHT] ||
        (keys[SDL_SCANCODE_D] && ki_sdl_config.menuKey(SDL_SCANCODE_D) == SDL_SCANCODE_RIGHT)) {
        held |= KI_FMV_HOLD_RIGHT;
    }
    return held;
}

/* Runs the ticks that the elapsed time owes. Returns true at the tick limit. */
static bool runTicks(double *accumulator, bool *changed) {
    while (*accumulator >= 1.0 / KI_ARCADE_HZ) {
        *accumulator -= 1.0 / KI_ARCADE_HZ;
        *changed = true;
        if (ki_desktop.localPicker) {
            ki_desktop_step_local_picker();
            if (!ki_desktop.localPicker) {
                *accumulator = 0;
                break;
            }
            continue;
        }
        ki_desktop_tick();
        if ((ki_desktop_cpu_driven() || ki_desktop_cabinet_demo()) &&
            ki_desktop_current_cpu()->stopped) {
            *accumulator = 0;
            break;
        }
        if (ki_desktop.options.limit &&
            (ki_desktop.options.sessionEnabled
                 ? ki_desktop.session.ticks
                 : ki_desktop.game.simulation.tick) >= ki_desktop.options.limit) {
            return true;
        }
    }
    return false;
}

/* The premultiplied overlay blends as source + destination * (1 - source alpha). */
static SDL_BlendMode premultiplied(void) {
    return SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                                      SDL_BLENDOPERATION_ADD, SDL_BLENDFACTOR_ONE,
                                      SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
}

/* Draws an open menu over the game at the size the game image fills on screen. */
static void presentOverlay(HostView *view) {
    int outputWidth, outputHeight;
    if (SDL_GetRendererOutputSize(view->renderer, &outputWidth, &outputHeight) ||
        outputWidth <= 0 || outputHeight <= 0) {
        return;
    }
    double scale =
        fmin((double)outputWidth / view->textureWidth, (double)outputHeight / view->textureHeight);
    unsigned width = (unsigned)fmin(lround(view->textureWidth * scale), 8192);
    unsigned height = (unsigned)fmin(lround(view->textureHeight * scale), 8192);
    if (!width || !height) {
        return;
    }
    if (width != view->overlayWidth || height != view->overlayHeight) {
        SDL_DestroyTexture(view->overlay);
        free(view->overlayPixels);
        view->overlay = SDL_CreateTexture(view->renderer, SDL_PIXELFORMAT_RGBA32,
                                          SDL_TEXTUREACCESS_STREAMING, (int)width, (int)height);
        view->overlayPixels = malloc((size_t)width * height * 4);
        if (!view->overlay || !view->overlayPixels) {
            SDL_DestroyTexture(view->overlay);
            free(view->overlayPixels);
            view->overlay = NULL;
            view->overlayPixels = NULL;
            view->overlayWidth = view->overlayHeight = 0;
            return;
        }
        view->overlayWidth = width;
        view->overlayHeight = height;
        SDL_SetTextureScaleMode(view->overlay, SDL_ScaleModeLinear);
        if (SDL_SetTextureBlendMode(view->overlay, premultiplied())) {
            SDL_SetTextureBlendMode(view->overlay, SDL_BLENDMODE_BLEND);
        }
    }
    if (!ki_desktop_menu_overlay(view->overlayPixels, width, height)) {
        return;
    }
    SDL_BlendMode mode;
    if (!SDL_GetTextureBlendMode(view->overlay, &mode) && mode == SDL_BLENDMODE_BLEND) {
        /* No custom blending here: undo the premultiplication. */
        for (size_t i = 0; i < (size_t)width * height * 4; i += 4) {
            unsigned alpha = view->overlayPixels[i + 3];
            for (unsigned c = 0; alpha && c < 3; ++c) {
                view->overlayPixels[i + c] =
                    (uint8_t)((view->overlayPixels[i + c] * 255u + alpha / 2) / alpha);
            }
        }
    }
    SDL_UpdateTexture(view->overlay, NULL, view->overlayPixels, (int)width * 4);
    SDL_RenderCopy(view->renderer, view->overlay, NULL, NULL);
}

/* Copies the frame to the window, first resizing the texture to the frame. */
static int presentFrame(HostView *view) {
    if (view->textureWidth != ki_desktop.imageWidth ||
        view->textureHeight != ki_desktop.imageHeight) {
        SDL_DestroyTexture(view->texture);
        view->texture =
            SDL_CreateTexture(view->renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                              ki_desktop.imageWidth, ki_desktop.imageHeight);
        if (!view->texture) {
            fprintf(stderr, "SDL texture resize: %s\n", SDL_GetError());
            ki_desktop_finish();
            return 2;
        }
        view->textureWidth = ki_desktop.imageWidth;
        view->textureHeight = ki_desktop.imageHeight;
        SDL_RenderSetLogicalSize(view->renderer, ki_desktop.imageWidth, ki_desktop.imageHeight);
        fprintf(stderr, "%s_FRAMEBUFFER width=%u height=%u\n", ki_sdl_config.label,
                ki_desktop.imageWidth, ki_desktop.imageHeight);
    }
    SDL_UpdateTexture(view->texture, NULL, ki_desktop_display_pixels(), ki_desktop.imageWidth * 4);
    SDL_SetRenderDrawColor(view->renderer, 0, 0, 0, 255);
    SDL_RenderClear(view->renderer);
    SDL_SetTextureScaleMode(view->texture, ki_desktop.bilinearFiltering ? SDL_ScaleModeLinear
                                                                        : SDL_ScaleModeNearest);
    SDL_RenderCopy(view->renderer, view->texture, NULL, NULL);
    presentOverlay(view);
    SDL_RenderPresent(view->renderer);
    return 0;
}

static void closeView(HostView *view) {
    for (unsigned p = 0; p < 2; ++p) {
        if (pads[p]) {
            SDL_GameControllerClose(pads[p]);
        }
    }
    SDL_DestroyTexture(view->overlay);
    free(view->overlayPixels);
    SDL_DestroyTexture(view->texture);
    SDL_DestroyRenderer(view->renderer);
    SDL_DestroyWindow(view->window);
    SDL_Quit();
}

int ki_desktop_run_window(void) {
    HostView view = {0};
    int status = openView(&view);
    if (status) {
        return status;
    }
    bool quit = false, focused = true, interrupted = false;
    uint64_t last = ki_ticks();
    double accumulator = 0;
    ki_desktop_render();
    if (ki_desktop.options.presentationUi) {
        ki_desktop_menu_preview();
    }
    bool cursorVisible = false;
    while (!quit) {
        bool wasOpen = ki_desktop_menu_active();
        ki_desktop_checkpoint_poll();
        quit = pollEvents(&focused, &interrupted);
        uint64_t now = ki_ticks();
        double delta = (now - last) / 1000000.0;
        last = now;
        bool active = focused || ki_desktop.options.windowTest;
        if (active && !ki_desktop.options.replay && !ki_desktop.options.demo) {
            sampleInput();
        }
        bool open = ki_desktop_menu_active();
        if (!open) {
            ki_audio_pause((ki_desktop.paused && !ki_desktop.localPicker) || !active);
        }
        if (delta > .25 || open != wasOpen) {
            delta = 0;
        }
        if (open) {
            delta = ki_desktop_menu_slow_delta(
                delta, active,
                (ki_desktop_fmv_playing() || ki_desktop_combo_watching()) ? fmvHeld() : 0);
        }
        const bool paused = ki_desktop.paused && !ki_desktop.localPicker;
        accumulator = ki_desktop_tick_budget(accumulator, delta, active, paused,
                                             interrupted || delta <= 0);
        interrupted = !active || paused;

        bool changed = false;
        if (runTicks(&accumulator, &changed)) {
            quit = true;
        }
        if (changed) {
            ki_desktop_render();
        }
        bool showCursor = open || ki_desktop_title_active();
        if (cursorVisible != showCursor) {
            SDL_ShowCursor(showCursor ? SDL_ENABLE : SDL_DISABLE);
            cursorVisible = showCursor;
        }
        if ((status = presentFrame(&view))) {
            return status;
        }
        SDL_Delay(1);
    }
    ki_desktop_render();
    ki_desktop_finish();
    closeView(&view);
    return (ki_desktop_cpu_driven() || ki_desktop_cabinet_demo()) &&
                   ki_desktop_current_cpu()->stopped
               ? 2
               : 0;
}
