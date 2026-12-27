#ifndef HEROS_TAIL_SHOP_H
#define HEROS_TAIL_SHOP_H

/* The mouse in the shop: a click on one of the wares that lie in a ring turns it to the front, and one on the ware in front buys it.
 * The words and arrows round them are those of a page (atlas.h). */

#include "menu_pointer.h"

/* On entry of the frame of the shop's list. */
void shop_wares(void);
/* The arrow beside them, or beside how many it shall be. */
void shop_arrow(uint32_t list, bool right);

#endif
