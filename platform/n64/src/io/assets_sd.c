/* Asset backend of the component ROMs: an SD package when its marker is present,
 * otherwise the ROM filesystem. The game uses assets.c. */
#include "assets.h"
#include "platform/n64/src/diagnostics/boot_trace.h"
#include <libdragon.h>
#include <stdio.h>
#include <limits.h>
#include <string.h>

#include "files.inc"

static void asset_source_init(void) {
    bool mounted = ki_n64_sd_mount();
    if (mounted) {
        FILE *marker = fopen("sd:/ki-port/assets/asset-set.txt", "rb");
        if (marker) {
            char line[32] = {0};
            bool valid = fgets(line, sizeof line, marker) && !strcmp(line, "KI-N64-ASSETS-1\n");
            fclose(marker);
            assertf(valid, "Invalid SD asset-set marker");
            use_sd = true;
        }
    }
    debugf("ASSETS source=%s sd_mounted=%u package=%u\n", ki_n64_assets_source(), mounted, use_sd);
}
