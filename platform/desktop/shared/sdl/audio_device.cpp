#include "platform/desktop/game/audio_device.h"
#include <SDL.h>
#include <cstdio>
static SDL_AudioDeviceID device;
static KiAudioPull pull;

static void callback(void *, Uint8 *stream, int bytes) {
    pull(reinterpret_cast<int16_t *>(stream), bytes / 2);
}

bool ki_audio_device_open(KiAudioPull fn, unsigned samples) {
    pull = fn;
    SDL_AudioSpec spec = {};
    spec.freq = 31250;
    spec.format = AUDIO_S16SYS;
    spec.channels = 1;
    spec.samples = samples;
    spec.callback = callback;
    device = SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0);
    if (!device) {
        fprintf(stderr, "SDL_OpenAudioDevice: %s\n", SDL_GetError());
    }
    return device != 0;
}

bool ki_audio_device_start() {
    if (!device) {
        return false;
    }
    SDL_PauseAudioDevice(device, 0);
    return true;
}

void ki_audio_device_reset() {
    if (device) {
        SDL_PauseAudioDevice(device, 1);
    }
}

void ki_audio_device_pause(bool paused) {
    if (device) {
        SDL_PauseAudioDevice(device, paused ? 1 : 0);
    }
}

void ki_audio_device_close() {
    if (device) {
        SDL_CloseAudioDevice(device);
        device = 0;
    }
}
