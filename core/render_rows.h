#ifndef KI_RENDER_ROWS_H
#define KI_RENDER_ROWS_H
/* Optional row tracking for Chicago Rooftop's feedback image: a platform can mark
 * which screen rows changed so drawing skips the rest. With
 * KI_FEEDBACK_REGION 0 (the default) every row is drawn and none of the
 * tracking symbols exist. The N64 game build enables it and supplies the
 * implementation. */
#ifndef KI_FEEDBACK_REGION
#define KI_FEEDBACK_REGION 0
#endif
#if KI_FEEDBACK_REGION
#include <stdint.h>
extern unsigned ki_feedback_region_requested, ki_feedback_region_mode, ki_feedback_region_pairs,
    ki_feedback_region_rows, ki_feedback_region_added;
extern uint8_t ki_feedback_region_mask[240];
void ki_feedback_region_begin(void);
void ki_feedback_region_finish(void);
int ki_feedback_region_edge_dependency_active(unsigned src, unsigned dst);

static inline int ki_feedback_region_edge_dependency(unsigned src, unsigned dst) {
    return ki_feedback_region_edge_dependency_active(src, dst);
}

static inline int ki_feedback_region_row(int y) {
    return !ki_feedback_region_mode ||
           (ki_feedback_region_mode == 2 && (unsigned)y < 240 && ki_feedback_region_mask[y]);
}

static inline int ki_feedback_region_dispatch(int y) {
    if (!ki_feedback_region_mode) {
        return 1;
    }
    return ki_feedback_region_row(y - 1) || ki_feedback_region_row(y) ||
           ki_feedback_region_row(y + 1);
}
#else
#define ki_feedback_region_mode 0

static inline int ki_feedback_region_edge_dependency(unsigned src, unsigned dst) {
    (void)src;
    (void)dst;
    return 0;
}

static inline int ki_feedback_region_row(int y) {
    (void)y;
    return 1;
}

static inline int ki_feedback_region_dispatch(int y) {
    (void)y;
    return 1;
}
#endif
#endif
