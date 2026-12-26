#ifndef HEROS_TAIL_STICK_HISTORY_H
#define HEROS_TAIL_STICK_HISTORY_H

#include <stdint.h>

/* A figure remembers the stick of its last 32 frames (docs/game-notes/controls.md#where-the-stick-was). While frames are
 * shorter than a sixtieth of a second, "so many frames ago" is made to mean so many sixtieths. */

enum { STICKS = 0x984, STICK_NEWEST = 0xD04, STICK_SIZE = 0x1C, STICK_FAR_OUT = 0x14, STICK_PLACES = 32 };

/* Around the game's function that adds the stick of this frame. */
void stick_history_before(uint32_t figure);
void stick_history_after(uint32_t figure);

#endif
