#ifndef HEROS_TAIL_MEASURE_H
#define HEROS_TAIL_MEASURE_H

#include <stdbool.h>

/* Finds out what this computer can draw, with the title of the game itself: it is about as much work as a level. The launcher
 * starts the game for that without a window and follows its lines. */

/* `screen` is as --measure takes it, 3420x2146@60, and `folder` where the settings are. False for something else. */
bool measure_begin(const char *screen, const char *folder);
bool measure_runs(void);
/* The window's thread, often. True once the program can end. */
bool measure_step(void);

#endif
