/* Port-only fighter VM bank, outside arcade RAM. The normal script cursor
 * and projectile actors carry the whole sequence through saves and rewind.
 * Poses are (frame, duration) pairs. Zero introduces a VM opcode. */
#define EYEDOL_ULTRA_BASE UINT32_C(0x89010000)

#define GROUP(n) 0, 1, 0x34, n
#define SOUND(n) 0, 44, n, 0
#define DRIVE(q8) 0, 17, ((q8) & 255), ((uint16_t)(q8) >> 8)
#define SCRIPT_ADDRESS(address)                                                                    \
    ((address) & 255), (((address) >> 8) & 255), (((address) >> 16) & 255), ((address) >> 24)

enum {
    EYEDOL_ULTRA_START = 12,
    EYEDOL_ULTRA_LAUNCH_HIT = 31,
};

/* Two active ticks, using Eyedol's existing hit responses. */
#define STRIKE(type, reach, top, bottom)                                                           \
    0, 4, 2, type, reach, top, 20, top, 20, bottom, reach, bottom

// clang-format off
#define HOOK GROUP(41), SOUND(101), 10,1, 11,1, 12,1, STRIKE(29,96,150,216), 13,2, 12,1
#define RAM GROUP(42), SOUND(101), 3,1, 4,1, 5,1, STRIKE(30,96,150,216), 6,2, 8,1, 10,1, 12,1, 14,1
#define CROSS GROUP(5), SOUND(100), 5,1, 7,1, STRIKE(17,88,150,184), 8,2, 10,1, 11,1
/* Projectile action 25 starts at mouth height and travels six units per tick. */
#define FIREBALL 0,21,76,85,25,96,0,0

static const uint8_t eyedol_ultra_script[] = {
    /* As with the arcade Ultras, skip the afterimage timer at zero breaker charge. */
    0,58,0xbb,0, SCRIPT_ADDRESS(EYEDOL_ULTRA_BASE + EYEDOL_ULTRA_START),
    0,18,0xf9,250,
    [EYEDOL_ULTRA_START] = 0,74, /* Begin Ultra. */
    0,18,0xdc,1,          /* Close the combo to further enders. */
    0,18,0x2c,6,          /* Enable movement along the attack axis. */

    /* 1-3. Step in low, turn through the kick and bring the knee up. */
    DRIVE(192),
    GROUP(14), SOUND(100), 1,1, 2,1, 3,1, STRIKE(19,86,178,213), 5,1, 6,1, 8,1, 10,1, 12,1,
    GROUP(12), 0,16,10,0, SOUND(100), 3,1, 5,1, 6,1, STRIKE(20,78,161,194),
    7,2, 9,1, 11,1, 14,1, 0,16,1,0,
    GROUP(11), SOUND(100), 2,1, 3,1, 4,1, STRIKE(28,88,170,225), 5,2, 7,1, 9,1, 10,1,

    /* 4-7. Plant, swing through and pull the club back over the shoulder. */
    DRIVE(0), HOOK, RAM,
    GROUP(3), 2,1, 4,1, SOUND(100), 6,1, 7,1, STRIKE(16,122,143,204), 8,2, 10,1, 12,1,
    CROSS,

    /* 8-10. Rock back to make room for the volley. Cycle the two breath
     * poses between shots and start forward while the third is in flight. */
    GROUP(33), 0,45,99,20, DRIVE(-1280),
    3,1, 7,1, 12,1, 16,1, 19,1, 21,1, DRIVE(0),
    FIREBALL, SOUND(122), 22,1, 23,1, 24,2, 23,1,
    FIREBALL, 24,1, 23,2, 24,1, 23,1,
    FIREBALL, 24,2, 23,1, 22,1,
    DRIVE(2816), 21,1, 18,1, 14,1, 10,1, 5,1,

    /* 11-17. Brake on the headbutt and finish the club flurry. */
    GROUP(29), SOUND(121), 3,1, 10,1, 7,1, STRIKE(24,65,150,214),
    DRIVE(1024), 4,2, 5,1, 7,1, 10,1, 15,1,
    DRIVE(96), HOOK, RAM,
    GROUP(2), 1,1, 3,1, SOUND(101), 5,1, 7,1, STRIKE(22,114,142,210), 8,2, 10,1, 12,1,
    CROSS, HOOK, RAM, DRIVE(0),

    /* 18. Hold the backswing, flash red and complete the Ultra on contact. */
    GROUP(36), 0,33,36,0, 0,18,0x8e,8, 0,45,187,20, SOUND(102),
    4,1, 7,1, 11,1, 14,2, 16,2, 18,1, 19,1, 20,1,
    STRIKE(EYEDOL_ULTRA_LAUNCH_HIT,125,137,198), 21,2, 0,18,0xf9,0, 0,74,
    22,2, 23,3, 28,3, 31,3, 33,3, 35,2, 37,2, 39,2, 40,2, 41,2, 42,2, 0,0,
};
// clang-format on

#undef GROUP
#undef SOUND
#undef DRIVE
#undef SCRIPT_ADDRESS
#undef STRIKE
#undef HOOK
#undef RAM
#undef CROSS
#undef FIREBALL

static bool eyedol_ultra_contains(uint32_t address) {
    return address - EYEDOL_ULTRA_BASE < sizeof eyedol_ultra_script;
}
