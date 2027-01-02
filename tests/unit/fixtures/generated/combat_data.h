/* Minimal synthetic tables for the combat, clock and save-state contracts.
 * Only action zero and a single test hit are populated. */
static const unsigned char air_wait_radius[KI_CHARACTER_COUNT + 1] = {0};
static const uint32_t script_base[KI_CHARACTER_COUNT] = {0};
static const unsigned char *const script_data[KI_CHARACTER_COUNT] = {0};
static const unsigned script_size[KI_CHARACTER_COUNT] = {0};
static const uint32_t script_shared_base = 0x1000;
static const unsigned char script_shared[] = {0, 0};
static const unsigned action_counts[KI_CHARACTER_COUNT] = {1, 1};
static const KiActionDef action_defs[KI_CHARACTER_COUNT][117] = {0};
static const unsigned char guard_selection[KI_CHARACTER_COUNT][22] = {0};
static const unsigned char guard_defs[KI_CHARACTER_COUNT][10][8] = {0};
static const unsigned char block_eligibility[32] = {1};
static const unsigned char hit_eligibility[255 * 20 + 256] = {0};
static const uint16_t combo_damage_scale[304] = {[1] = 256};
static const unsigned char fighter_front_orders[KI_CHARACTER_COUNT][KI_CHARACTER_COUNT] = {0};
static const unsigned char morph_enders[KI_CHARACTER_COUNT][12] = {0};
static const unsigned char reaction_defs[KI_CHARACTER_COUNT][64][8] = {0};
static const unsigned char hit_defs[KI_CHARACTER_COUNT][128][32] = {
    [0][1] = {[0] = 255, [1] = 8, [23] = 5, [30] = 2},
};
static const unsigned char knockdown_responses[KI_CHARACTER_COUNT] = {0};
static const int16_t hit_scores[256] = {0};
static const unsigned hurt_counts[KI_CHARACTER_COUNT] = {0};
static const int16_t hurt_points[KI_CHARACTER_COUNT][7][8] = {0};
static const unsigned char orbit_cosine[64] = {0};
static const int16_t orbit_geometry[3][3] = {0};
static const uint16_t projectile_impact_commands[2] = {0};
static const uint32_t crouch_pose_roots[KI_CHARACTER_COUNT] = {0};
