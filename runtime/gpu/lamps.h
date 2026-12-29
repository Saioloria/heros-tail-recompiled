#ifndef HT_GPU_LAMPS_H
#define HT_GPU_LAMPS_H

/* The light of fire and magic on whatever is near, for each pixel. */

#include <stdbool.h>

#include "shaders.h"

enum { MOST_LAMPS = LAMPS };
/* A place in the world, its light and how far that goes in the game; `strength` from 0 to 1 while it comes and goes. */
typedef struct { float at[3], color[3], reach, strength; } Lamp;

/* Any thread. */
void lamps_set(const Lamp *lamps, int count);

/* The rest is for the renderer's thread. 0 is off, 2 the strongest. */
void lamps_strength(int strength);
void lamps_next_frame(void);
bool lamps_on(void);
const LampPixel *lamps_pixel(void);
/* How much stronger the game's own light on figures becomes. */
float lamps_figures(void);
/* Lets what glows shine on a figure, or on a loose thing, by the constants of its draw. */
void lamps_shine_on(float (*constants)[4], bool is_figure);

#endif
