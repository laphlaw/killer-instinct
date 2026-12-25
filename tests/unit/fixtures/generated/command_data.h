/* Synthetic selector programs. Addresses, action IDs and parameters are test inputs. */
static const uint8_t cmd_bytes[] = {
    3, 1,  2,  0, 17, 23, /* Forward on the latest sample. */
    0, 19, 29,            /* Unconditional release action. */
};
static const CmdProgram cmd_programs[] = {
    {0x1000, 0, 6},
    {0x2000, 6, 3},
};
static const unsigned cmd_candidates[] = {0, 1};
static const CmdGroup cmd_groups[] = {
    {.mask = 1, .first = 0, .count = 1},
    {.mask = 1, .release = 1, .hold = 2, .first = 1, .count = 1},
};
static const CmdTable cmd_tables[][3] = {{{0, 2}}};
static const unsigned cmd_characters[] = {0};
static const unsigned cmd_gate_counts[] = {2};
static const uint8_t cmd_gate_members[1][2][32] = {{[1] = {[2] = 1u << 3}}};
static const uint8_t cmd_radius[12] = {0};

typedef struct {
    uint32_t address;
    unsigned offset, length;
} CmdPermissionRawSegment;

static const uint8_t cmd_permission_bytes[] = {0xab, 0xcd};
static const CmdPermissionRawSegment cmd_permission_segments[] = {{0x3000, 0, 2}};
