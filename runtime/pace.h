#ifndef HEROS_TAIL_PACE_H
#define HEROS_TAIL_PACE_H

#include <stdint.h>

#include <SDL3/SDL_video.h>

/* How smoothly the game ran, for whoever reads the log afterwards: a line every five minutes, after a change of the picture and at the end, and
 * a warning for each stutter. Loading, films and what nobody sees do not count. */

/* A new picture came to the window, so many ms after the last one. */
void pace_shown(SDL_Window *window, float took);
/* Once a frame of the game: where it plays, 0 while a level is being loaded. */
void pace_level(uint32_t level, uint32_t part);
/* The game ends. Any thread. */
void pace_ends(void);

#endif
