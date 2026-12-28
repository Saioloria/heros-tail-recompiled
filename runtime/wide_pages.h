#ifndef HEROS_TAIL_WIDE_PAGES_H
#define HEROS_TAIL_WIDE_PAGES_H

/* The atlas, the shop and the extras in a wide picture: their frames and texts get wider, up to 16:9, and what is in
 * them moves apart. The game keeps its own boxes; the wide ones are only there while it draws or the mouse asks. */

#include <stdint.h>

#include "menu_pointer.h"

/* In the frame of a page. */
void wide_pages_is(uint32_t page);
/* After the last painter of a frame. */
void wide_pages_were_drawn(void);
/* Lay the parts out wide, and as the game has them. */
void wide_pages_lay(void);
void wide_pages_take_back(void);
/* How much farther from the middle something is, 1 in 4:3. */
float wide_pages_spread(void);
/* Where that brings a place of the game's 640, and a box in there. */
float wide_pages_at(float x);
MenuBox wide_pages_box(MenuBox box);

/* In the frame of the map in a page: learns from the game's function that keeps it inside how far it may go when it is
 * wide. A picture that is not wide enough for that gets larger. */
void wide_pages_measure_map(uint32_t map, uint32_t function);

#endif
