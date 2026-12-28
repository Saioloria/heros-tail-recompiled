#ifndef HEROS_TAIL_FONT_PLACES_H
#define HEROS_TAIL_FONT_PLACES_H

/* Where the characters of the game's fonts begin in their pictures. The disc has them up to a texel too far right and down,
 * which only shows when they are drawn larger than on the Xbox: then their left and upper edges are cut
 * (docs/game-notes/archives.md#fonts). */

#include <stdint.h>

/* Once a frame, before the game draws its interface. `fonts` points to the archive with the fonts, 0 before it is there. */
void font_places_fit(uint32_t fonts);

#endif
