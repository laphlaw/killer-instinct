/* Configures Linux controls and starts the shared SDL host. */
#include "platform/desktop/shared/sdl/host.h"
#include "platform/desktop/shared/app.h"

static const char windowTitle[] = "Killer Instinct — Native Steam Deck";
static const uint32_t windowFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_FULLSCREEN_DESKTOP;

/* Each row is Left, Right, Up, Down, LP, MP, HP, LK, MK, HK. */
static const unsigned ki_sdl_keyboard_map[2][10] = {
    {SDL_SCANCODE_A, SDL_SCANCODE_D, SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_F, SDL_SCANCODE_G,
     SDL_SCANCODE_H, SDL_SCANCODE_V, SDL_SCANCODE_B, SDL_SCANCODE_N},
    {SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_U,
     SDL_SCANCODE_I, SDL_SCANCODE_O, SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L},
};

static int keycode(SDL_Scancode key) {
    return key > SDL_SCANCODE_UNKNOWN && key < SDL_NUM_SCANCODES ? (int)key : -1;
}

static SDL_Scancode sdlMenuKey(SDL_Scancode key) {
    switch (key) {
    case SDL_SCANCODE_W:
        return SDL_SCANCODE_UP;
    case SDL_SCANCODE_S:
        return SDL_SCANCODE_DOWN;
    case SDL_SCANCODE_A:
        return SDL_SCANCODE_LEFT;
    case SDL_SCANCODE_D:
        return SDL_SCANCODE_RIGHT;
    default:
        return key;
    }
}

static unsigned sdlInitialsArrows(const bool *keys) {
    return (keys[SDL_SCANCODE_LEFT] ? 1u : 0) | (keys[SDL_SCANCODE_RIGHT] ? 2u : 0) |
           (keys[SDL_SCANCODE_UP] ? 4u : 0) | (keys[SDL_SCANCODE_DOWN] ? 8u : 0);
}

const KiSdlHostConfig ki_sdl_config = {
    .label = "LINUX",
    .windowTitle = windowTitle,
    .windowFlags = windowFlags,
    .keyboardMap = ki_sdl_keyboard_map,
    .keycode = keycode,
    .menuKey = sdlMenuKey,
    .initialsArrows = sdlInitialsArrows,
};

int main(int argc, const char **argv) {
    return ki_desktop_run(argc, argv);
}
