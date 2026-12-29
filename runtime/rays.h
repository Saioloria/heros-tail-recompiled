#ifndef HEROS_TAIL_RAYS_H
#define HEROS_TAIL_RAYS_H

/* Finds what of a level's land a ray meets first. */

#include "land.h"

typedef struct Rays Rays;
typedef struct { uint32_t triangle; float distance; bool from_behind; } RayHit;

/* Leaves and grass are left out. NULL when there is no memory. The land has to stay. */
Rays *rays_make(const Land *land);
void rays_free(Rays *rays);
/* `along` is one unit long. False when nothing is nearer than `reach`. Any thread. */
bool rays_meet(const Rays *rays, const float from[3], const float along[3], float reach, RayHit *hit);

#endif
