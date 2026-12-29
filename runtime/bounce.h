#ifndef HEROS_TAIL_BOUNCE_H
#define HEROS_TAIL_BOUNCE_H

/* Worked out once for each corner of a level when it is loaded: how open it is, the colour that what stands around gives it, and the
 * light of lava. What moves is asked for where it is, for the lava alone. */

#include <SDL3/SDL_atomic.h>

#include "land.h"

typedef struct Bounce Bounce;

/* How open the ground is, seen from above: a corner of a meadow can be far from the rock that stands on it. Up to four floors lie
 * over each other at a place, each with its height from 1 to 65535, 0 for none, and its openness, 128 for what stays as it is. The lowest bit of the first height
 * says that here and in the three texels after it there is one floor only, which goes on evenly. */
enum { FLOORS = 4 };
typedef struct {
    uint32_t width, height;
    float x, z, texel, low, span;       /* where the first texel begins, how large it is; height 0 and how far 65535 is above it */
    uint16_t (*heights)[FLOORS];
    uint8_t (*open)[FLOORS];
} Ground;

/* On several threads. NULL when there is no memory, or once `stopped` is no longer 0. */
Bounce *bounce_make(const Land *land, SDL_AtomicInt *stopped);
void bounce_free(Bounce *bounce);
/* For each corner its tone, red, green and blue, and its openness, by which its paint is multiplied, and then the light of lava, which
 * is added. What is painted black stays black that way, as the land around dark crystals. */
typedef struct { uint8_t tone[3], open, lava[3], unused; } BounceCorner;
enum { TONE_ONE = 100, OPEN_ONE = 128, LAVA_ONE = 128 };          /* what stays as it is, and the full brightness of a texture */
const BounceCorner *bounce_paint(const Bounce *bounce);
/* NULL when it has none. */
const Ground *bounce_ground(const Bounce *bounce);
/* What reaches a place, 1 for the full brightness of a texture, added to `light`, and to `from` where it comes from. Any thread. */
void bounce_at(const Bounce *bounce, const float at[3], float light[3], float from[3]);

#endif
