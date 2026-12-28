#ifndef HEROS_TAIL_ATLAS_H
#define HEROS_TAIL_ATLAS_H

/* The mouse and the keyboard in the atlas: the map goes along with the hand that holds it, and the labels around it
 * can be clicked (docs/game-notes/menus.md). */

#include "menu_pointer.h"

/* On entry of the frame of the atlas. */
void atlas_page(const MenuAddresses *game);
/* The same for the frame that all pages have, of which only those of the extras are meant. */
void atlas_extras(const MenuAddresses *game);
/* On entry of the function that moves its map and keeps it inside. */
void atlas_map(uint32_t function);
/* On entry of the function that lets the map follow the chosen place: for a teleport pass. */
void atlas_places(void);

#endif
