#include "arcade_cpu.h"
#include "platform/n64/n64_error.h"
#include "platform/n64/src/io/assets.h"
#include "core/ai/cpu_ai_data.h"
#include <libdragon.h>
#include <stdio.h>
#include <string.h>

static uint8_t hud74[256];
static bool hud74_ready;

static bool read_cpu_hud74(void *context, uint32_t address, uint64_t *value) {
    (void)context;
    if (!hud74_ready || !value || address < 0x88094b00u || address > 0x88094bf8u ||
        (address & 7u)) {
        return false;
    }
    unsigned offset = address - 0x88094b00u;
    uint64_t word = 0;
    for (unsigned i = 0; i < 8; ++i) {
        word |= (uint64_t)hud74[(offset + i) ^ 1u] << (i * 8);
    }
    *value = word;
    return true;
}

void ki_n64_arcade_cpu_begin(KiArcadeAi *cpu, KiCpuAiDifficultyState *difficulty, KiGame *game,
                             const unsigned characters[2], unsigned arena, bool attract,
                             unsigned progression, uint8_t setting, uint32_t session_seed,
                             uint8_t speed_ports) {
    if (!game->combat.cpu_mask) {
        cpu->initialized = false;
        return;
    }
    if (!hud74_ready) {
        int handle = ki_n64_asset_open("/hud.bin");
        uint8_t header[16];
        if (!(handle >= 0 && ki_n64_asset_read_at(handle, 0, header, sizeof header) &&
              !memcmp(header, "KIHU", 4) && header[7] == 2 &&
              ki_n64_asset_read_at(handle, 16, hud74, sizeof hud74))) {
            ki_n64_fatal("Original CPU HUD74 asset unavailable");
        }
        ki_n64_asset_close(handle);
        hud74_ready = true;
    }

    bool ok;
    if (attract) {
        ok = ki_arcade_ai_attract_operator(cpu, game, characters[0], characters[1], arena, setting,
                                           difficulty->adjustment, read_cpu_hud74, NULL, stderr);
    } else {
        if (!cpu->arcade_run || cpu->attract_profile) {
            ki_arcade_ai_new_seeded_run(cpu, session_seed, stderr);
            *difficulty = (KiCpuAiDifficultyState){0};
        }
        const unsigned human_side = game->combat.cpu_mask == 1;
        uint8_t bout = (uint8_t)progression;
        uint8_t cpu_flags[2] = {human_side ? 16 : 0, human_side ? 0 : 16};
        difficulty->special_actor = 0;
        KiCpuAiDifficultyContext context = {
            .state = difficulty,
            .progression_low = &bout,
            .operator_low = &setting,
            .cpu_p1 = &cpu_flags[0],
            .cpu_p2 = &cpu_flags[1],
            .read_byte = ki_cpu_ai_data_read_byte,
        };
        KiCpuAiDifficultyResult result = ki_cpu_ai_difficulty_derive(&context);
        if (result.status != KI_CPU_AI_DIFFICULTY_INITIALIZER_REQUIRED) {
            ki_n64_fatal("Original CPU difficulty unsupported: source=%08lx read=%08lx",
                         (unsigned long)result.source_address, (unsigned long)result.read_address);
        }
        KiArcadeAiBout config = {
            .human_character = characters[human_side],
            .cpu_character = characters[human_side ^ 1],
            .stage = arena,
            .difficulty = *difficulty,
        };
        ok =
            ki_arcade_ai_begin_selected_bout(cpu, game, &config, read_cpu_hud74, NULL, speed_ports);
    }

    if (!ok) {
        ki_n64_fatal("Original CPU initialization failed: %s source=%08lx read=%08lx",
                     cpu->stop_reason ? cpu->stop_reason : "unknown", (unsigned long)cpu->source_pc,
                     (unsigned long)cpu->read_address);
    }
    debugf("N64_ORIGINAL_AI stage=%u p1=%u p2=%u mask=%u level=%u source_schedule_qualified=0"
           " setting=%u breaker_frequency=%u\n",
           arena, characters[0], characters[1], game->combat.cpu_mask, cpu->config.effective_level,
           setting, game->combat.cpu_breaker_frequency);
}
