/* Configures Windows cabinet input and starts the shared SDL host. */
#include "platform/desktop/shared/sdl/host.h"
#include "platform/desktop/shared/app.h"
#include "cabinet_keys.h"

static const char windowTitle[] = "Killer Instinct";
static const uint32_t windowFlags = SDL_WINDOW_RESIZABLE;

static int keycode(SDL_Scancode key) {
    return key > SDL_SCANCODE_UNKNOWN && key < SDL_NUM_SCANCODES ? (int)key : -1;
}

static SDL_Scancode sdlMenuKey(SDL_Scancode key) {
    return key;
}

static unsigned sdlInitialsArrows(const bool *keys) {
    (void)keys;
    return 0;
}

const KiSdlHostConfig ki_sdl_config = {
    .label = "WINDOWS",
    .windowTitle = windowTitle,
    .windowFlags = windowFlags,
    .keyboardMap = ki_sdl_keyboard_map,
    .keycode = keycode,
    .menuKey = sdlMenuKey,
    .initialsArrows = sdlInitialsArrows,
};

int main(int argc, const char **argv) {
    SDL_SetMainReady();
    return ki_desktop_run(argc, argv);
}
