/* Replay the calibration fights with the host combat engine. Score each subset
 * against the complete trail using the same span painter as the cartridge. */
#include "core/game/game.h"
#include "core/generated/fighter_stream_data.h"
#include "core/generated/hit_effects_data.h"
#include "core/render_rows.h"
#include "runtime/projected_stage.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const unsigned surface_bgr = 0;
#include "core/effects/hit_effects_render.h"
#include "platform/n64/src/render/fighters/raw_fighters/shadow_spans.inc"

typedef struct {
    unsigned until, p1, p2;
} Pad;

static const Pad ender[] = {{38, 2, 1},   {48, 0, 0},   {78, 0, 2},   {80, 0, 1},  {81, 0, 17},
                            {116, 0, 0},  {117, 0, 64}, {120, 0, 0},  {123, 1, 0}, {124, 258, 0},
                            {300, 0, 0},  {338, 2, 1},  {348, 0, 0},  {378, 1, 0}, {380, 2, 0},
                            {381, 18, 0}, {410, 1, 0},  {411, 33, 0}, {436, 1, 0}, {441, 33, 0},
                            {442, 34, 0}, {443, 2, 0},  {540, 0, 0}};
static const Pad heavy_punch[] = {{38, 2, 1},   {48, 0, 0},    {78, 0, 2},   {80, 0, 1},
                                  {81, 0, 17},  {116, 0, 0},   {117, 0, 64}, {120, 0, 0},
                                  {123, 1, 0},  {124, 258, 0}, {400, 0, 0},  {477, 64, 0},
                                  {479, 65, 0}, {480, 66, 0},  {481, 2, 0},  {700, 0, 0}};

/* Charged shadow moves. Hold heavy punch before entering each motion. */
static const Pad fulgore[] = {{120, 0, 0},  {220, 64, 0}, {221, 66, 0},
                              {222, 72, 0}, {223, 74, 0}, {320, 0, 0}};
static const Pad orchid[] = {{120, 0, 0}, {221, 65, 0}, {222, 66, 0}, {320, 0, 0}};
static const Pad thunder[] = {{120, 0, 0},  {220, 64, 0}, {223, 68, 0}, {226, 72, 0},
                              {229, 73, 0}, {232, 65, 0}, {320, 0, 0}};

typedef struct {
    unsigned stage, p1, p2, ticks, draw_cost;
    const Pad *pads;
    unsigned charge_tick, action; /* A queued action replaces the pad motion when nonzero. */
} Replay;

/* Calibrated trade-off between draw count and total absolute RGB error per frame.
 * The two heavy-punch recordings share a cost because they cover the same move. */
static const Replay fights[] = {
    {KI1_STAGE_MOUNTAIN_TEMPLE, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 540, 184400, ender},
    {KI1_STAGE_INDUSTRIAL_WAREHOUSE, KI_CHARACTER_FULGORE, KI_CHARACTER_ORCHID, 204, 202122, NULL},
    {KI1_STAGE_CHICAGO_ROOFTOP, KI_CHARACTER_ORCHID, KI_CHARACTER_JAGO, 204, 23912, NULL},
    {KI1_STAGE_CANYON, KI_CHARACTER_THUNDER, KI_CHARACTER_RIPTOR, 204, 53561, NULL},
    {KI1_STAGE_MOUNTAIN_TEMPLE, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 700, 195771,
     heavy_punch},
    {KI1_STAGE_BOXING_GYM, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 700, 195771, heavy_punch},
    /* Match the Mountain Temple fight replays. Preserve the length of these
     * trails even when removing an end pose would score well on pixel error. */
    {KI1_STAGE_MOUNTAIN_TEMPLE, KI_CHARACTER_FULGORE, KI_CHARACTER_SABREWULF, 320, 250000, fulgore,
     220},
    {KI1_STAGE_MOUNTAIN_TEMPLE, KI_CHARACTER_ORCHID, KI_CHARACTER_SABREWULF, 320, 250000, orchid,
     220},
    {KI1_STAGE_MOUNTAIN_TEMPLE, KI_CHARACTER_THUNDER, KI_CHARACTER_SABREWULF, 320, 300000, thunder,
     220},
    {KI1_STAGE_MOUNTAIN_TEMPLE, KI_CHARACTER_SABREWULF, KI_CHARACTER_JAGO, 162, 250000, NULL, 40,
     84},
    {KI1_STAGE_MOUNTAIN_TEMPLE, KI_CHARACTER_CINDER, KI_CHARACTER_SABREWULF, 162, 250000, NULL, 40,
     50},
    {KI1_STAGE_MOUNTAIN_TEMPLE, KI_CHARACTER_RIPTOR, KI_CHARACTER_SABREWULF, 162, 250000, NULL, 40,
     77},
    {KI1_STAGE_MOUNTAIN_TEMPLE, KI_CHARACTER_GLACIUS, KI_CHARACTER_SABREWULF, 162, 250000, NULL, 40,
     64},
    {KI1_STAGE_MOUNTAIN_TEMPLE, KI_CHARACTER_SPINAL, KI_CHARACTER_SABREWULF, 240, 250000, NULL, 40,
     98},
};

enum { MAX_TRAIL = 6, PIXELS = 320 * 240 };

static KiGame game;
static uint8_t *fighters;
static uint16_t palette[128], reference[PIXELS], candidate[PIXELS];
static size_t fighter_bytes;
static uint8_t color[32];

static unsigned char *read_bank(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(1);
    }
    assert(fseek(f, 0, SEEK_END) == 0);
    long bytes = ftell(f);
    assert(bytes > 0);
    rewind(f);
    unsigned char *out = malloc((size_t)bytes);
    assert(out && fread(out, 1, (size_t)bytes, f) == (size_t)bytes);
    fclose(f);
    *size = (size_t)bytes;
    return out;
}

static void draw(uint16_t *pixels, const KiEffect *e) {
    const KiFighterGroup *g = &ki_fighter_groups[e->character][e->group];
    assert(g->body_rle && e->frame <= g->frames && g->offset + g->bytes <= fighter_bytes);
    const uint8_t *group = fighters + g->offset;
    const uint8_t *at = group + 4 + e->frame * 4;
    unsigned offset = ki_fx_le16(at) | (ki_fx_le16(at + 2) << 16);
    assert(offset < g->bytes);
    KiHitEffectVisual v = {e->sx,
                           e->sy,
                           (e->scale * (e->stretch_x ? e->stretch_x : 4096)) >> 12,
                           (e->scale * (e->stretch_y ? e->stretch_y : 4096)) >> 12,
                           e->facing,
                           0};
    draw_shadow_spans(pixels, &v, group + offset, palette, 0, 320, 240);
}

static void render(uint16_t *pixels, const KiEffect *const *ghosts, unsigned count, unsigned keep) {
    for (unsigned i = 0; i < PIXELS; ++i) {
        pixels[i] = 0x214f;
    }
    for (unsigned i = 0; i < count; ++i) {
        if (keep & (1u << i)) {
            draw(pixels, ghosts[i]);
        }
    }
}

static unsigned error(void) {
    unsigned sum = 0;
    for (unsigned i = 0; i < PIXELS; ++i) {
        unsigned a = reference[i], b = candidate[i];
        if (a == b) {
            continue;
        }
        sum += abs(color[a >> 11] - color[b >> 11]) +
               abs(color[(a >> 6) & 31] - color[(b >> 6) & 31]) +
               abs(color[(a >> 1) & 31] - color[(b >> 1) & 31]);
    }
    return sum;
}

static void score(unsigned draw_cost, bool keep_tail) {
    const KiEffect *ghosts[MAX_TRAIL];
    unsigned count = 0;
    for (int j = 31; j >= 0; --j) {
        unsigned slot = game.effects.order[j];
        const KiEffect *e = &game.effects.actors[slot];
        if (slot >= 2 && e->type == 31 && e->frame && !(e->render_flags & 1)) {
            assert(count < MAX_TRAIL);
            ghosts[count++] = e;
        }
    }
    if (count < 2) {
        return;
    }
    printf("%u %u", draw_cost, (unsigned)keep_tail);
    for (unsigned i = 0; i < count; ++i) {
        const KiEffect *e = ghosts[i];
        assert(e->character < 16 && e->frame < 256 && e->group < 256);
        printf(" %u", (e->group << 12) | (e->frame << 4) | e->character);
    }
    printf(" |");
    unsigned full = (1u << count) - 1;
    render(reference, ghosts, count, full);
    /* Every candidate keeps the frontmost ghost. */
    for (unsigned mask = 1u << (count - 1); mask < full; ++mask) {
        render(candidate, ghosts, count, mask);
        printf(" %u", error());
    }
    puts(" 0");
}

static void play(const Replay *r, const uint8_t *effects, const KiProjectedScene7 *rooftop) {
    if (r->stage == KI1_STAGE_CANYON) {
        assert(ki_game_reset_canyon_players(&game, r->p1, r->p2, 0));
        assert(ki_game_canyon_scene_init(&game, effects, KI_FX_BYTES));
    } else if (r->stage == KI1_STAGE_CHICAGO_ROOFTOP) {
        assert(ki_game_reset_chicago_rooftop_players_from(&game, r->p1, r->p2, 0, NULL));
        assert(ki_game_chicago_rooftop_scene_init(&game, rooftop));
    } else {
        assert(ki_game_reset_players(&game, r->p1, r->p2, 0));
        game.simulation.stage = r->stage;
    }
    game.combat.round_ticks = 0;
    const Pad *pad = r->pads;
    for (unsigned t = 0; t < r->ticks; ++t) {
        KiTickInput input = {.tick = t};
        if (r->charge_tick && t == r->charge_tick) {
            game.combat.commands[0].charge_count = 3;
            if (r->action) {
                game.combat.commands[0].queued_action = r->action;
            }
        }
        if (pad) {
            if (t == pad->until) {
                ++pad;
            }
            input.held[0] = pad->p1;
            input.held[1] = pad->p2;
        } else if (!r->action) {
            if (t == 38 || t == 105) {
                game.combat.commands[0].afterimage = 40;
            }
            unsigned phase = t % 48, forward = game.simulation.fighters[0].facing > 0 ? 2 : 1;
            if (phase < 20) {
                input.held[0] = forward;
            } else if (phase < 28) {
                input.held[0] = 4 | forward;
            } else if (phase == 28 || phase == 40) {
                input.held[0] = 1u << (4 + (t / 48) % 6);
            }
        }
        assert(ki_game_step(&game, effects, &input));
        score(r->draw_cost, r->charge_tick != 0);
    }
}

int main(int argc, char **argv) {
    if (argc != 4) {
        fprintf(stderr, "usage: %s fighters effects rooftop\n", argv[0]);
        return 1;
    }
    size_t effect_bytes, stage_bytes;
    fighters = read_bank(argv[1], &fighter_bytes);
    uint8_t *effects = read_bank(argv[2], &effect_bytes), *stage = read_bank(argv[3], &stage_bytes);
    static KiProjectedAsset asset;
    static KiProjectedScene7 seed;
    assert(effect_bytes == KI_FX_BYTES && fighter_bytes >= 272);
    assert(ki_projected_asset_open(&asset, stage, stage_bytes, KI1_STAGE_CHICAGO_ROOFTOP));
    assert(ki_projected_scene7_boot(&seed, &asset));
    /* Use a single reference palette in all fights so color selection cannot influence the fit. */
    for (unsigned i = 0; i < 120; ++i) {
        palette[i] = (i >> 2) * 0x421;
    }
    for (unsigned i = 120; i < 128; ++i) {
        palette[i] = (fighters[16 + i * 2] << 8) | fighters[17 + i * 2];
    }
    for (unsigned i = 0; i < 32; ++i) {
        color[i] = i * 255 / 31;
    }
    for (unsigned i = 0; i < sizeof fights / sizeof *fights; ++i) {
        play(&fights[i], effects, &seed);
    }
    free(stage);
    free(effects);
    free(fighters);
}
