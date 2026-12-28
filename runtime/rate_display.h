#ifndef HEROS_TAIL_RATE_DISPLAY_H
#define HEROS_TAIL_RATE_DISPLAY_H

/* The frame rate at the upper left of the game, in its own font: the number alone, or a box with how long the last frames
 * took. SETTING_RATE_DISPLAY says which, F3 goes on to the next. */

#include <stdint.h>

#include "skip.h"

typedef enum { RATE_HIDDEN, RATE_NUMBER, RATE_DETAILS, RATE_DISPLAYS } RateDisplay;

/* The window's thread: how many frames a second there should be. */
void rate_display_wants(int rate);
/* After the interface was drawn by this painter. */
void rate_display_paint(const SkipAddresses *game, uint32_t painter);

#endif
