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

/* A line in the middle of the screen in the same font, for others that say something for a moment. `size` is 1 for the game's usual letters,
 * `strength` is up to 0x80. */
void rate_display_say(const SkipAddresses *game, uint32_t painter, const char *what, int y, float size, int strength);
/* The same from x, y on, and a rectangle, with red in the lowest byte of the colour. */
void rate_display_write(const SkipAddresses *game, uint32_t painter, const char *what, int x, int y, float size, uint32_t color);
void rate_display_fill(const SkipAddresses *game, uint32_t painter, int x, int y, int w, int h, uint32_t color);

#endif
