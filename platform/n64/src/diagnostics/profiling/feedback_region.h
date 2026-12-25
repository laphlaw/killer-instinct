#pragma once
#include "core/render_rows.h"
#include <stddef.h>
/* Caller retains an8-byte-aligned65536-byte region until release. Invalid
 * NULL/extent/alignment or active-pass binds leave the existing owner intact.
 * Release only after a completed tick and before the stage bank is reused. */
int ki_feedback_region_bind(void *, size_t);
void ki_feedback_region_release(void);
