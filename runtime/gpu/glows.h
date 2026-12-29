#ifndef HT_GPU_GLOWS_H
#define HT_GPU_GLOWS_H

/* The light of what glows but has none in the game: sparks, magic, lava that shoots up, beams, Sparx. It is read off the draws
 * themselves, and the many small ones are gathered into a few lights that change slowly. For the renderer's thread. */

#include <stdint.h>

#include "lamps.h"
#include "nv2a_backend.h"

/* A draw into the world that blends, or a figure, by the name of its program. `added` says that it only makes the picture brighter. */
void glows_see(const Nv2aRawBatch *batch, const uint32_t *reg, uint32_t program, bool added);
/* Those of the frame that ends, without what the game's own lights light up already. How many. */
int glows_next_frame(const Lamp *own, int own_count, Lamp *out, int room);

#endif
