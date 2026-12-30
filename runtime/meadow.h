#ifndef HEROS_TAIL_MEADOW_H
#define HEROS_TAIL_MEADOW_H

/* Where grass grows in a level, worked out from its land when it is loaded and fixed to the world: how much of it at each place, and the
 * colour the ground has there once all of its sheets are drawn. */

#include "bounce.h"
#include "land.h"
#include "sun_map.h"

/* `much` is how far in the meadow it is, 0 at its edge. `sun` is how much of the sun gets there, `sky` how much of the sky, `paint` how
 * bright the ground is painted, 128 as its picture is. `healed` is both once the dark crystal nearby is broken. `open` is 128 for what
 * stays as it is. */
typedef struct {
    float at[3];
    uint8_t color[3], much;
    uint8_t sun, sky, paint, rank;
    int8_t normal[2];           /* x and z */
    uint8_t open, turn;
    uint8_t healed[3], healed_paint;
} MeadowPoint;

/* A square of it. Its points are in the order of their rank, so that the first ones alone are a thinner meadow. `heals` are the meshes of the
 * land below that have a second paint. */
enum { MEADOW_HEALS = 4 };
typedef struct { float low[3], high[3]; uint32_t first, count; uint16_t heals[MEADOW_HEALS]; int heal_count; } MeadowPart;

typedef struct {
    MeadowPoint *points;        /* one for each tuft */
    MeadowPart *parts;
    uint32_t point_count, part_count;
} Meadow;

/* On several threads. NULL when there is none, or no memory. `map` may be NULL; `seen` is from sun_map_corners(). */
Meadow *meadow_make(const Land *land, const SunMap *map, const uint8_t (*seen)[4], float per_unit);
/* Fills in `open`. */
void meadow_open(Meadow *meadow, const Ground *ground);
void meadow_free(Meadow *meadow);

#endif
