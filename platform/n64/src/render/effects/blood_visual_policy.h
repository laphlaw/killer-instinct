#pragma once
/* N64 ordinary blood(type17) only: FULL0(default), HALF1(even fixed slots), OFF2.
 * Changes presentation only; original actors/RNG/lifetimes remain unchanged. */
void ki_n64_blood_mode(unsigned mode);
unsigned ki_n64_blood_mode_get(void);
