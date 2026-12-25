#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
/* A complete SD package is selected once; missing files never fall back into a
 * different asset set. Without its marker, the standalone ROM stays usable. */
void ki_n64_assets_init(void);
#define KI_N64_SD_ASSETS_ROOT "sd:/Killer-Instinct-64-assets"
bool ki_n64_sd_mount(void);
const char *ki_n64_assets_source(void);
void *ki_n64_asset_load(const char *, int *);
/* Cart64 whole-file decoding only; random-access assets retain raw readers. */
struct KiStagePreload;
bool ki_n64_asset_load_stage(const char *, void *, unsigned, int *, const struct KiStagePreload *);
bool ki_n64_asset_load_into(const char *, void *, unsigned, int *);
int ki_n64_asset_open(const char *);
/* Caller closes this stream; same complete-package routing, no fallback. */
FILE *ki_n64_asset_fopen(const char *);
/* Seek returns status0/-1, never the file position. Size preserves position. */
int ki_n64_asset_seek(int, int, int);
int ki_n64_asset_size(int);
int ki_n64_asset_read(void *, int, int, int);
void ki_n64_asset_close(int);
bool ki_n64_asset_read_at(int, uint32_t, void *, size_t);
#ifdef __cplusplus
}
#endif
