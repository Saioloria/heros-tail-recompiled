#ifndef HEROS_TAIL_BOUNCE_H
#define HEROS_TAIL_BOUNCE_H

/* The light that the lava of a level gives what is around it. The land gets it once for each corner when the level is loaded, what
 * moves is asked for where it is. */

#include "land.h"

typedef struct Bounce Bounce;

/* NULL when the level has no lava, or there is no memory. */
Bounce *bounce_make(const Land *land);
void bounce_free(Bounce *bounce);
/* For each corner what is added to its paint, red, green and blue, 128 for the full brightness of a texture. */
const uint8_t (*bounce_paint(const Bounce *bounce))[4];
/* What reaches a place, 1 for the full brightness of a texture, added to `light`, and to `from` where it comes from. Any thread. */
void bounce_at(const Bounce *bounce, const float at[3], float light[3], float from[3]);

#endif
