#pragma once
/* N64-only complete-frame CPU publication; all other ranges retain SDK WB. */
void ki_n64_frame_publish(volatile const void *pixels, unsigned long bytes);
