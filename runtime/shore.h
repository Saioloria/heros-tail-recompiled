#ifndef HEROS_TAIL_SHORE_H
#define HEROS_TAIL_SHORE_H

/* Seen from above: how deep the water of a level is at each place and how near the shore, worked out from its land when it is loaded. */

#include "land.h"

/* `texels` are the depth up to SHORE_SHALLOW and up to SHORE_DEEP units, how far the nearest land that breaks through the surface is, up to
 * SHORE_WIDE units, and how far the nearest waterfall, up to SHORE_CHURNS. */
enum { SHORE_SHALLOW = 2, SHORE_DEEP = 14, SHORE_WIDE = 4, SHORE_CHURNS = 8 };
typedef struct { uint32_t width, height; float x, z, texel; uint8_t (*texels)[4]; } Shore;

/* NULL when there is no water, or no memory. */
Shore *shore_make(const Land *land);
void shore_free(Shore *shore);

#endif
