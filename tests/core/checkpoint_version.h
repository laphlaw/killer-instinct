#ifndef CHECKPOINT_VERSION_H
#define CHECKPOINT_VERSION_H

/* Version that ki_game_save writes for an ordinary match. This is stated
 * separately from the private enum in core/game/state.c so that changing the
 * checkpoint format fails these tests until someone reviews it.
 *
 * 72 gave the retained fighter fields 74 and 78 their shared pair-axis meaning
 * without moving any field. 73 (timeout results) and 74 (defeat retries) reuse
 * the result-owner word and are written only for those matches. */
enum { CHECKPOINT_VERSION = 72 };

#endif
