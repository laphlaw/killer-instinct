#pragma once
#include "selection.h"
int ki_cabinet_title_init(const void *, size_t);
int ki_cabinet_title_draw(KiSelection *, uint16_t *, unsigned blink, unsigned credits,
                          unsigned required_credits);
/* The free-play home title still. Its menu rows are drawn by the caller. */
int ki_cabinet_home_title_draw(uint16_t *);
/* Pure BGR555 overlay. Counter and blink accumulator are already advanced by
 * the caller. Cabinet price/clock policy is explicit, separate from this draw. */
void ki_cabinet_continue_draw(KiSelection *, uint16_t *, int counter, unsigned credits,
                              unsigned required_credits, unsigned freeplay, int accumulator);
int ki_cabinet_continue_counter(unsigned ticks);
void ki_cabinet_home_continue_draw(KiSelection *, uint16_t *, unsigned ticks);
void ki_cabinet_versus_continue_draw(KiSelection *, uint16_t *, unsigned ticks, unsigned loser);
void ki_cabinet_game_over_draw(KiSelection *, uint16_t *);
/* Original HUD74 art; combat surface is RGBA5551. Pure blink draw. */
int ki_cabinet_prompts_init(const void *, size_t);
void ki_cabinet_demo_draw(uint16_t *, unsigned blink, unsigned credits);
void ki_cabinet_join_draw(uint16_t *, unsigned blink, unsigned side);
