#!/usr/bin/env python3
"""Write placeholder versions of the private generated headers.

The game includes headers made from the arcade ROM. A fresh clone does not have
them, so CI compiles against these stand-ins instead. Each one declares the
names, types and array sizes that the code uses, filled with zeros or made-up
offsets. None of them is read from arcade data, and a program built with them
cannot play.

The files go to their own folder, never to build/generated or core/generated,
so they cannot replace a real header in a working checkout. Compilers find
them through -iquote; see tools/ci/synthetic.mk.

  OUT/include/build/generated/  headers the desktop, N64 and core code include
  OUT/include/core/generated/   tables the shared core includes
  OUT/include/                  headers the N64 game build makes in its own folder
  OUT/n64-playable/             headers from the N64 asset bundle
  OUT/opening/                  headers for the N64 opening logos
"""

import argparse
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NOTE = "Synthetic placeholder from tools/ci/synthetic_inputs.py. No arcade data."
CHARACTERS = 11


def c_header(body, guard=None):
    """A C header with the synthetic note and the given declarations."""
    lines = [f"/* {NOTE} */", "#pragma once"]
    if guard:
        lines += [f"#ifndef {guard}", f"#define {guard}"]
    lines += [line.rstrip() for line in body.strip("\n").splitlines()]
    if guard:
        lines.append("#endif")
    return "\n".join(lines) + "\n"


def stage_catalog():
    """List the KI2 stage pack from its tracked manifest, without its assets."""
    pack = json.loads((ROOT / "content/packs/stages/ki2/pack.json").read_text())
    rows = [
        " X("
        + ",".join(
            json.dumps(field)
            for field in (row["runtime_path"], "KI2: " + row["name"], row["name"], row["key"])
        )
        + ")"
        for row in pack["stages"]
    ]
    return "#define KI2_STAGE_PACK_CATALOG(X) \\\n" + " \\\n".join(rows)


# Headers under build/generated. The consumers declare the struct types.
GENERATED = {
    "attract_data.h": """
static const KiAttractScene ki_attract_scenes[16] = {0};
static const struct {
    unsigned scene, frame, command;
} ki_attract_events[1] = {0};
""",
    "attract_overlay_data.h": """
typedef struct {
    int x, y;
    unsigned count;
    const unsigned char *const *lines;
} KiAttractText;
static const KiAttractText ki_attract_text[20] = {0};
""",
    "audio_data.h": """
#include "audio/character_sound_data.h"
static const uint16_t ki_audio_commands[1] = {0};
static const KiAudioEntry ki_audio_entries[1] = {{0, 0, 0}};
static const KiAudioRange ki_audio_ranges[11] = {{0, 0}};
static const uint8_t ki_audio_stage_mountain_temple[4] = {0};
static const KiAudioSourceTable ki_audio_source_tables[11] = {{0, 0, 0, 0}};
""",
    "combat_data.h": f"""
static const unsigned char air_wait_radius[{CHARACTERS + 1}] = {{0}};
static const unsigned char script_bank[1] = {{0}};
static const uint32_t script_base[{CHARACTERS}] = {{0}};
static const unsigned char *const script_data[{CHARACTERS}] = {{
    script_bank, script_bank, script_bank, script_bank, script_bank, script_bank,
    script_bank, script_bank, script_bank, script_bank, script_bank,
}};
static const unsigned script_size[{CHARACTERS}] = {{0}};
static const uint32_t script_shared_base = 0;
static const unsigned char script_shared[1] = {{0}};
static const unsigned action_counts[{CHARACTERS}] = {{0}};
static const KiActionDef action_defs[{CHARACTERS}][117] = {{0}};
static const unsigned char guard_selection[{CHARACTERS}][22] = {{0}};
static const unsigned char guard_defs[{CHARACTERS}][10][8] = {{0}};
static const unsigned char block_eligibility[32] = {{0}};
static const unsigned char hit_eligibility[255 * 20 + 256] = {{0}};
static const uint16_t combo_damage_scale[304] = {{0}};
static const unsigned char fighter_front_orders[{CHARACTERS}][{CHARACTERS}] = {{0}};
static const unsigned char morph_enders[{CHARACTERS}][12] = {{0}};
static const unsigned char reaction_defs[{CHARACTERS}][64][8] = {{0}};
static const unsigned char hit_defs[{CHARACTERS}][128][32] = {{0}};
static const unsigned char knockdown_responses[{CHARACTERS}] = {{0}};
static const int16_t hit_scores[256] = {{0}};
static const unsigned hurt_counts[{CHARACTERS}] = {{0}};
static const int16_t hurt_points[{CHARACTERS}][7][8] = {{0}};
static const unsigned char orbit_cosine[64] = {{0}};
static const int16_t orbit_geometry[3][3] = {{0}};
static const uint16_t projectile_impact_commands[2] = {{0}};
static const uint32_t crouch_pose_roots[{CHARACTERS}] = {{0}};
""",
    "command_data.h": f"""
#include <stdint.h>
static const uint8_t cmd_bytes[1] = {{0}};
static const CmdProgram cmd_programs[1] = {{0}};
static const unsigned cmd_candidates[1] = {{0}};
static const CmdGroup cmd_groups[1] = {{0}};
static const CmdTable cmd_tables[{CHARACTERS}][3] = {{0}};
static const unsigned cmd_characters[{CHARACTERS}] = {{0}};
static const unsigned cmd_gate_counts[{CHARACTERS}] = {{0}};
static const uint8_t cmd_gate_members[{CHARACTERS}][24][32] = {{0}};
static const uint8_t cmd_radius[12] = {{0}};
typedef struct {{
    uint32_t address;
    unsigned offset, length;
}} CmdPermissionRawSegment;
static const uint8_t cmd_permission_bytes[1] = {{0}};
static const CmdPermissionRawSegment cmd_permission_segments[1] = {{0}};
""",
    "cpu_ai_data.h": """
#include <stddef.h>
#include <stdint.h>
#define KI_ORIGINAL_CPU_AI_BANK_COUNT 1u
static const int32_t ki_cpu_ai_shrine_setup[2][6] = {{0}};
static const int32_t ki_cpu_ai_altar_setup[2][6] = {{0}};
static const int32_t ki_cpu_ai_lava_setup[2][6] = {{0}};
static const int32_t ki_cpu_ai_warehouse_setup[2][6] = {{0}};
static const int32_t ki_cpu_ai_castle_setup[6][6] = {{0}};
typedef struct {
    uint32_t original_address;
    size_t size;
    const uint8_t *bytes;
} KiOriginalCpuAiDataBank;
static const KiOriginalCpuAiDataBank ki_original_cpu_ai_banks[KI_ORIGINAL_CPU_AI_BANK_COUNT] = {0};
""",
    "ending_data.h": f"""
static const unsigned ki_ending_lists[{CHARACTERS}][7] = {{0}};
static const KiEndingSceneInfo ki_ending_scenes[1] = {{0}};
static const KiEndingSceneInfo ki_boss_scenes[6] = {{0}};
""",
    "ki2_stage_pack.h": stage_catalog,
    "portrait_timing.h": "#define KI_PORTRAIT_TIMING_AVAILABLE 0",
    "records_ui_data.h": """
#include <stdint.h>
static const uint8_t ki_record_grid[28] = {0};
static const uint8_t ki_record_glyph_offset[42] = {0};
typedef struct {
    uint8_t mask, x, y;
} KiRecordChord;
static const KiRecordChord ki_record_chords[30] = {0};
static const uint16_t ki_record_qualify_palette[128] = {0};
""",
    "victory_audio_data.h": """
static const struct {
    unsigned character, frame, command;
} ki_victory_audio[1] = {0};
""",
}

# Byte offsets into the hit-effects bank, in the order the real header lists
# them. Each table gets its own 4 KiB, so tests that build a bank can fill one
# table without writing over another.
HIT_EFFECT_TABLES = """
SCRIPTS BLOOD_DEFS BLOOD_BONUS ANATOMY FLASH_TYPES COSINES BLOOD_PALETTES FLASH_PALETTES
STATUS_DEFS STATUS_COLORS PARTICLE_DEFS PARTICLE_PALETTES GROUP_1 GROUP_6 GROUP_10 GROUP_50
GROUP_51 GROUP_54 GROUP_56 ANATOMY_SABREWULF ANATOMY_JAGO ANATOMY_ORCHID ANATOMY_THUNDER
ANATOMY_GLACIUS ANATOMY_CINDER ANATOMY_RIPTOR ANATOMY_SPINAL RESOURCE_ANGLES CANYON_ACTORS
CANYON_FRAME_MAP GROUP_200 SCRIPT_28 ANATOMY_EYEDOL_PREFIX FINISHER_SCRIPTS
""".split()
HIT_EFFECT_TABLE_BYTES = 4096


def hit_effects_data():
    lines = [
        f"#define KI_FX_{name} {index * HIT_EFFECT_TABLE_BYTES}u"
        for index, name in enumerate(HIT_EFFECT_TABLES)
    ]
    lines += [
        "#define KI_FX_SCRIPT_28_BYTES 256u",
        "#define KI_FX_ANATOMY_EYEDOL_PREFIX_BYTES 256u",
        "#define KI_FX_FINISHER_SCRIPTS_BYTES 256u",
        "#define KI_FX_SCRIPT_COUNT 63u",
        f"#define KI_FX_BYTES {len(HIT_EFFECT_TABLES) * HIT_EFFECT_TABLE_BYTES}u",
        "typedef struct { unsigned group, offset, bytes, frames; } KiEffectGroup;",
        "static const KiEffectGroup ki_effect_groups[1] = {0};",
        "static const unsigned char ki_blood_group_57[8] = {0};",
        "static const unsigned char ki_sabrewulf_trail_group[8] = {0};",
        "static const unsigned short ki_sabrewulf_trail_palette[128] = {0};",
        "static const unsigned short ki_riptor_blood_palette[128] = {0};",
        "typedef struct { unsigned source, offset, bytes; } KiEffectSourceSpan;",
        "static const unsigned ki_effect_anatomy_sources[12] = {0};",
        "static const KiEffectSourceSpan ki_effect_source_spans[1] = {0};",
    ]
    return "\n".join(lines)


# Headers under core/generated. The arrays keep the sizes the code indexes.
CORE = {
    "fighter_data.h": (
        "KI_FIGHTER_DATA_H",
        """
#include <stdint.h>
typedef struct {
    uint32_t colors_offset, coverage_offset, overlays_offset;
    uint16_t width, height;
    int16_t origin_x, origin_y;
    uint16_t overlays_count, reserved;
    uint32_t raw_offset, raw_bytes;
} KiSpriteFrame;
typedef struct {
    uint16_t x, y, color;
    uint8_t coverage, pad;
} KiSpriteOverlay;
""",
    ),
    "fighter_stream_data.h": (
        "KI_FIGHTER_STREAM_DATA_H",
        f"""
#include <stdint.h>
#define KI_FIGHTER_ASSET_VERSION 3
#define KI_FIGHTER_ASSET_CHARACTERS {CHARACTERS}
typedef struct {{
    uint32_t offset, bytes;
    uint16_t frames, actual_group;
    uint16_t body_rle, additive_rle;
}} KiFighterGroup;
static const KiFighterGroup ki_fighter_groups[KI_FIGHTER_ASSET_CHARACTERS][200] = {{0}};
static const KiFighterGroup ki_fighter_character_effect_groups[KI_FIGHTER_ASSET_CHARACTERS][200] = {{0}};
typedef struct {{
    uint32_t sector;
    uint16_t sectors, group;
    KiFighterGroup body, glow;
}} KiCinematic;
#define ki_fighter_effect_groups ki_fighter_character_effect_groups[1]
#include "core/generated/fighter_cinematics.h"
""",
    ),
    "fighter_stream_native_cinematics.h": (
        None,
        """
static const KiCinematic ki_cinematics[KI_FIGHTER_ASSET_CHARACTERS][25] = {0};
#define KI_BODY_GROUP_CAPACITY 4096
#define KI_BODY_RUN_CAPACITY 16
#define KI_BODY_COLOR_CAPACITY 16
#define KI_BODY_STREAM_BYTES 4096
#define KI_EFFECT_STREAM_BYTES 4096
""",
    ),
    "hit_effects_data.h": ("KI_HIT_EFFECTS_DATA_H", hit_effects_data),
    "hud_data.h": (
        "KI_HUD_DATA_H",
        f"""
static const unsigned ki_hud_offsets[31] = {{0}};
#define KI_HUD_GLYPHS 31
#define KI_HUD_VERSION 2
static const unsigned ki_hud_character_name[{CHARACTERS}] = {{0}};
#define KI_HUD_BYTES 1
typedef struct {{
    unsigned offset, bytes;
}} KiComboGlyph;
#define KI_COMBO_VERSION 1
#define KI_COMBO_BYTES (KI_COMBO_ADDITIVE_PALETTE_OFFSET + 32 * 2)
#define KI_COMBO_GLYPHS 46
#define KI_COMBO_PALETTE_OFFSET 16
#define KI_COMBO_ADDITIVE_PALETTE_OFFSET 272
static const unsigned char ki_combo_flight[112] = {{0}};
static const unsigned char ki_combo_rating_ids[10] = {{0}};
#define KI_COMBO_FLYING_COUNT 15
static const KiComboGlyph ki_combo_flying[KI_COMBO_FLYING_COUNT] = {{0}};
#define KI_COMBO_RATING_COUNT 18
static const KiComboGlyph ki_combo_rating[KI_COMBO_RATING_COUNT] = {{0}};
#define KI_COMBO_DIGITS_COUNT 11
static const KiComboGlyph ki_combo_digits[KI_COMBO_DIGITS_COUNT] = {{0}};
#define KI_COMBO_READY_COUNT 2
static const KiComboGlyph ki_combo_ready[KI_COMBO_READY_COUNT] = {{0}};
""",
    ),
}

# Headers that the N64 game build writes to its output folder.
N64_GAME = {
    "arcade_join_prompt.h": """
static const uint8_t ki_hud_press_start[16] = {0};
""",
    "gym_audio_blocks.h": """
#define GYM_PACKED_BYTES 16
static const GymBlock gym_blocks[] = {{0, 8, 0}};
""",
    "cartridge_cinematics.h": """
extern const KiCinematic ki_cinematics[KI_FIGHTER_ASSET_CHARACTERS][25];
#ifdef KI_N64_DEFINE_CARTRIDGE_CINEMATICS
const KiCinematic ki_cinematics[KI_FIGHTER_ASSET_CHARACTERS][25] = {0};
#endif
#define KI_N64_CINEMATIC_GLOW_FULL_READ_BYTES 0
#define KI_BODY_GROUP_CAPACITY 4096
#define KI_BODY_RUN_CAPACITY 16
#define KI_BODY_COLOR_CAPACITY 16
#define KI_BODY_STREAM_BYTES 4096
#define KI_EFFECT_STREAM_BYTES 4096
""",
    "chicago_rooftop_ultra64_data.h": """
static const uint16_t chicago_rooftop_ultra64_palette[] = {0};
static const uint8_t chicago_rooftop_ultra64_still[34][50] = {0};
""",
}

# Headers from the N64 asset bundle (N64_PLAYABLE_ASSETS).
N64_PLAYABLE = {
    "audio-vadpcm-bank.h": """
static const struct {
    unsigned key, frames;
} ki_vadpcm_bank[1] = {0};
""",
    "audio_logpcm_table.h": """
#include <stdint.h>
static const int16_t ki_logpcm_table[256] = {0};
""",
    "reactor_hud_spans_data.h": """
#define KI_REACTOR_COMBO_BANK_HASH UINT32_C(0)
static const KiFlyingGlyphSpans hud_atlas[15] = {0};
""",
    "storm_hud_peak_data.h": """
static const HudFlightPose flight_plans[1] = {0};
""",
    "thunder_glow_data.h": """
enum {
    KI_THUNDER_GLOW_GROUP_OFFSET = 0,
    KI_THUNDER_GLOW_GROUP_BYTES = 0,
    KI_THUNDER_GLOW_SCRATCH = 16
};
static const KiThunderGlowPose ki_thunder_glow_poses[1] = {0};
""",
}

# The RSP palette is assembly: 32 halfwords.
HUD_PALETTE = f"# {NOTE}\nHudPalette:\n    .hword " + ",".join(["0"] * 32) + "\n"

LOGO_BATCH = "typedef struct {\n    uint16_t pair, count, first_index, tri_count;\n} %s;"
LOGO_MESH = """
static const T3DVertPacked {0}_verts[1] = {{0}};
static const {1} {0}_batches[1] = {{0}};
static const uint8_t {0}_indices[3] = {{0}};
"""

# Headers for the N64 opening logos (OPENING_DATA), one folder per logo.
OPENING = {
    "rare/rare_logo3d_data.h": """
#include <stdint.h>
#include <t3d/t3d.h>
#define RARE_SCALE 1.0f
#define RARE_FOV_Y 1.0f
#define RARE_DISTANCE 1.0f
#define RARE_NEAR 1.0f
#define RARE_FAR 2.0f
#define RARE_ENV 32
#define RARE_GLOW_W 32
#define RARE_GLOW_H 40
#define RARE_GLOW_INNER 1.0f
#define RARE_TEXT_W 128
#define RARE_TEXT_H 16
#define RARE_HALF_W 1.0f
#define RARE_HALF_H 1.0f
#define RARE_GOLD_FIRST 0
#define RARE_GOLD_BATCHES 1
#define RARE_NAVY_FIRST 0
#define RARE_NAVY_BATCHES 1
#define RARE_R_FIRST 0
#define RARE_R_BATCHES 1
#define RARE_RIM_FIRST 0
#define RARE_RIM_BATCHES 1
#define RARE_RIM_VERT_FIRST 1
#define RARE_RIM_VERT_END 2
#define RARE_RIM_GAIN 1.0f
#define RARE_AMBIENT {0, 0, 0, 0xFF}
#define RARE_KEY {0, 0, 0, 0xFF}
#define RARE_KEY_DIR {{0.0f, 0.0f, 1.0f}}
#define RARE_FLASH_R 0
#define RARE_FLASH_G 0
#define RARE_FLASH_B 0
"""
    + LOGO_BATCH % "RareBatch"
    + """
typedef struct {
    float x, y, z, yaw, pitch, roll, flash;
} RarePose;
"""
    + LOGO_MESH.format("rare", "RareBatch")
    + """
static const RarePose rare_poses[1] = {0};
static const float rare_text_quad[5] = {0};
static const uint16_t rare_gold_env[RARE_ENV * RARE_ENV] __attribute__((aligned(16))) = {0};
static const uint16_t rare_navy_env[RARE_ENV * RARE_ENV] __attribute__((aligned(16))) = {0};
static const uint16_t rare_r_env[RARE_ENV * RARE_ENV] __attribute__((aligned(16))) = {0};
static const uint16_t rare_rim_env[RARE_ENV * RARE_ENV] __attribute__((aligned(16))) = {0};
static const uint8_t rare_text[RARE_TEXT_W * RARE_TEXT_H] __attribute__((aligned(16))) = {0};
static const uint8_t rare_glow[RARE_GLOW_W * RARE_GLOW_H] __attribute__((aligned(16))) = {0};
""",
    "logo3d/nintendo_logo3d_data.h": """
#include <stdint.h>
#include <t3d/t3d.h>
#define LOGO_SCALE 1.0f
#define LOGO_OBJECT_COUNT 1
#define LOGO_FOV_Y 1.0f
#define LOGO_NEAR 1.0f
#define LOGO_FAR 2.0f
#define LOGO_AMBIENT 0
#define LOGO_KEY 0
#define LOGO_KEY_DIR 0.0f, 0.0f, 1.0f
#define LOGO_CULL T3D_FLAG_CULL_BACK
#define LOGO_CHROME_W 64
#define LOGO_CHROME_H 32
#define LOGO_PRESENTS_W 128
#define LOGO_PRESENTS_H 16
"""
    + LOGO_BATCH % "LogoBatch"
    + """
typedef struct {
    uint16_t first_batch, batch_count;
    float pivot[3];
} LogoObject;
typedef struct {
    float cam[6];
    float object[LOGO_OBJECT_COUNT][3];
    float scroll[2];
    uint16_t hidden;
} LogoPose;
"""
    + LOGO_MESH.format("logo", "LogoBatch")
    + """
static const LogoObject logo_objects[LOGO_OBJECT_COUNT] = {0};
static const LogoPose logo_poses[1] = {0};
#define LOGO_REFLECT_S0 0.0f
#define LOGO_REFLECT_T0 0.0f
static const uint16_t logo_chrome[LOGO_CHROME_W * LOGO_CHROME_H] __attribute__((aligned(16))) = {0};
static const uint8_t logo_presents[LOGO_PRESENTS_W * LOGO_PRESENTS_H] __attribute__((aligned(16))) = {0};
#define LOGO_PRESENTS_LETTERS 1
static const T3DVertPacked logo_presents_verts[1] = {0};
static const uint32_t logo_presents_colors[1][LOGO_PRESENTS_LETTERS] = {0};
""",
    "u64hd/ultra64hd_logo3d_data.h": """
#include <stdint.h>
#include <t3d/t3d.h>
#define U64HD_SCALE 1.0f
#define U64HD_FOV_Y 1.0f
#define U64HD_DISTANCE 1.0f
#define U64HD_WALL_W 8
#define U64HD_WALL_H 8
#define U64HD_WALL_STEP 1.0f
#define U64HD_WALL_X 0.0f
#define U64HD_WALL_Y 0.0f
#define U64HD_STRIKE_W 64
#define U64HD_STRIKE_H 32
#define U64HD_SHEEN_W 128
#define U64HD_SHEEN_H 2
#define U64HD_SMOKE 64
#define U64HD_FLARE 32
#define U64HD_SIGN_X 0.0f
#define U64HD_SIGN_Y 0.0f
"""
    + LOGO_BATCH % "U64Batch"
    + """
typedef struct {
    float zoom, x, y;
    uint8_t prim[3], env[3];
    float flash, glow;
    uint8_t sign;
    float strike, lift, pulse, sheen, mix;
    uint8_t hot[3];
    float spark, spark_x, spark_y;
} U64Pose;
enum {
    U64HD_BADGE_BATCHES = 1,
    U64HD_SIGN_FIRST = 0,
    U64HD_SIGN_BATCHES = 1,
    U64HD_FACE_FIRST = 0,
    U64HD_FACE_BATCHES = 1
};
"""
    + LOGO_MESH.format("u64", "U64Batch")
    + """
static const U64Pose u64_poses[1] = {0};
static const uint8_t u64_wall[U64HD_WALL_W * U64HD_WALL_H] __attribute__((aligned(16))) = {0};
static const uint8_t u64_smoke[U64HD_SMOKE * U64HD_SMOKE] __attribute__((aligned(16))) = {0};
static const uint8_t u64_flare[U64HD_FLARE * U64HD_FLARE] __attribute__((aligned(16))) = {0};
static const uint8_t u64_sheen[U64HD_SHEEN_W * U64HD_SHEEN_H] __attribute__((aligned(16))) = {0};
static const uint8_t u64_strike[U64HD_STRIKE_W * U64HD_STRIKE_H] __attribute__((aligned(16))) = {0};
""",
    "ki/ki_logo3d_data.h": """
#include <stdint.h>
#include <t3d/t3d.h>
#define KI_SCALE 1.0f
#define KI_OBJECT_COUNT 14
#define KI_FOV_Y 1.0f
#define KI_NEAR 1.0f
#define KI_FAR 2.0f
#define KI_ENV 64
#define KI_GLOW_RGB 0, 0, 0
#define KI_ILLER_FIRST 2
#define KI_NSTINCT_FIRST 7
"""
    + LOGO_BATCH % "KiBatch"
    + """
typedef struct {
    uint16_t first_batch, batch_count;
    float pivot[3];
} KiObject;
typedef struct {
    float cam[6];
    float tip[KI_OBJECT_COUNT];
    float roll[KI_OBJECT_COUNT];
    float scale[KI_OBJECT_COUNT];
    float dx[KI_OBJECT_COUNT];
    float clip[2];
    uint8_t burst;
} KiPose;
"""
    + LOGO_MESH.format("ki", "KiBatch")
    + """
static const KiObject ki_objects[KI_OBJECT_COUNT] = {0};
static const KiPose ki_poses[1] = {0};
#define KI_CHROME_DARK 0, 0, 0
#define KI_CHROME_LIGHT 0, 0, 0
static const uint8_t ki_env[KI_ENV * KI_ENV] __attribute__((aligned(16))) = {0};
/* Not zero, as in the real header: the code tests picture < KI_GLOW_FROM. */
#define KI_GLOW_FROM 1
#define KI_GLOW_COUNT 1
#define KI_GLOW_W 40
#define KI_GLOW_H 30
#define KI_HUG_W 128
#define KI_HUG_H 30
#define KI_HUG_X 0
#define KI_HUG_Y 0
#define KI_HUG_SCALE_X 1.0f
#define KI_HUG_SCALE_Y 1.0f
static const uint8_t ki_glow_wide[KI_GLOW_COUNT][KI_GLOW_W * KI_GLOW_H] __attribute__((aligned(16))) = {0};
static const uint8_t ki_glow_hug[KI_HUG_W * KI_HUG_H] __attribute__((aligned(16))) = {0};
static const uint8_t ki_glow_strength[KI_GLOW_COUNT] = {0};
static const uint8_t ki_glow_heat[KI_GLOW_COUNT] = {0};
static const uint8_t ki_glow_colour[KI_GLOW_COUNT][6] = {0};
""",
}


def files():
    """Map each output path, relative to the output folder, to its text."""
    out = {}
    for name, body in GENERATED.items():
        out[f"include/build/generated/{name}"] = c_header(body() if callable(body) else body)
    for name, (guard, body) in CORE.items():
        out[f"include/core/generated/{name}"] = c_header(body() if callable(body) else body, guard)
    for name, body in N64_GAME.items():
        out[f"include/{name}"] = c_header(body)
    for name, body in N64_PLAYABLE.items():
        out[f"n64-playable/{name}"] = c_header(body)
    out["n64-playable/storm_hud_peak_palette.inc"] = HUD_PALETTE
    for name, body in OPENING.items():
        out[f"opening/{name}"] = c_header(body)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument(
        "--output",
        type=Path,
        default=ROOT / "build/synthetic",
        help="Folder for the headers (default build/synthetic)",
    )
    args = parser.parse_args()
    out = args.output.resolve()
    # Inside the checkout only build/synthetic is safe: the same file names
    # elsewhere would overwrite real private headers.
    safe = (ROOT / "build/synthetic").resolve()
    if out.is_relative_to(ROOT.resolve()) and not out.is_relative_to(safe):
        parser.error("inside the checkout, --output must be under build/synthetic")
    for relative, text in files().items():
        path = out / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        # Leave unchanged files alone so make does not rebuild everything.
        if not path.is_file() or path.read_text() != text:
            path.write_text(text)
    print(out)


if __name__ == "__main__":
    raise SystemExit(main())
