#ifndef HEROS_TAIL_SUN_MAP_H
#define HEROS_TAIL_SUN_MAP_H

/* How far from the sun the first thing is that its light meets, for a whole level at once. Made when the level is loaded and
 * fixed to the world, so that no shadow depends on where the camera is. */

#include "land.h"

enum { SUN_MAP_REACH = 4 };

typedef struct {
    uint32_t width, height;
    /* 65535 is nearest to the sun, 0 is nothing. The lowest bit says that no edge is within SUN_MAP_REACH texels, so that one of them
     * is as good as all. The next one says that nothing within them throws a shadow on what is seen here. */
    uint16_t *nearness;
    /* What a place in the world, with 1 as its fourth number, is multiplied by for its texel and for its nearness from 0 to 1. */
    float across[4], down[4], toward[4];
    float direction[3];         /* to the sun */
    float texel, span;          /* in the world's units: one texel, and nearness from 0 to 1 */
} SunMap;

/* The sun's direction in degrees: 0 along x and 90 along z, and how high it stands. On several threads. */
bool sun_map_make(const Land *land, float direction, float height, SunMap *map);
/* For each corner of the land its normal and how much of the sky it sees, each from 0 to 255. NULL when there is no memory. */
uint8_t (*sun_map_corners(const Land *land))[4];
/* Of the land below the sky: how bright it is painted, 1 for the colours of its textures, and which part of it the sun reaches. */
typedef struct { float brightness, lit; } SunShare;
SunShare sun_map_share(const Land *land, const SunMap *map, const uint8_t (*corners)[4]);
void sun_map_free(SunMap *map);

#endif
