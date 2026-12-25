#pragma once
#include <SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#define KI_CPATH(v) (v)
const char *ki_sdl_data_path(const char *name);
const char *ki_sdl_assets(void);
const char *ki_sdl_resources(void);
bool ki_sdl_write_stream(const char *, bool (*write_data)(FILE *, const void *), const void *);
bool ki_sdl_write(const char *, const void *, size_t);
bool ki_sdl_read(const char *, void *, size_t, size_t *);
bool ki_sdl_png(const char *, const uint8_t *, unsigned, unsigned);

typedef struct {
    const char *label;
    const char *windowTitle;
    uint32_t windowFlags;
    const unsigned (*keyboardMap)[10];
    int (*keycode)(SDL_Scancode);
    SDL_Scancode (*menuKey)(SDL_Scancode);
    unsigned (*initialsArrows)(const bool *keys);
} KiSdlHostConfig;

extern const KiSdlHostConfig ki_sdl_config;
