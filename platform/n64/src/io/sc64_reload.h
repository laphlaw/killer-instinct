#pragma once

/* Poll at a frame boundary, outside RDP/RSP recording and asset operations.
 * Only SC64's AUX control channel is used; no USB ROM scratch space is reserved. */
void ki_n64_sc64_reload_init(void);
void ki_n64_sc64_reload_poll(void);
/* Warm-boot into the same ROM once, for the reload check. */
#ifdef KI_N64_RELOAD_SELFTEST
void ki_n64_sc64_reload_selftest(void);
#define KI_N64_SC64_RELOAD_SELFTEST(frame)                                                         \
    do {                                                                                           \
        if ((frame) == 180)                                                                        \
            ki_n64_sc64_reload_selftest();                                                         \
    } while (0)
#else
#define KI_N64_SC64_RELOAD_SELFTEST(frame) ((void)0)
#endif
