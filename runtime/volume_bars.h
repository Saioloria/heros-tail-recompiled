#ifndef HEROS_TAIL_VOLUME_BARS_H
#define HEROS_TAIL_VOLUME_BARS_H

/* The two volumes in the game's options as a number too, in the game's font beside their bars
 * (docs/game-notes/menus.md#a-menu-and-its-rows). */

#include "menu_pointer.h"
#include "skip.h"

/* Where the game finds the functions that draw such a row and take what its bar was moved to. */
#define VOLUME_BARS_DRAW 0xFE210000u
#define VOLUME_BARS_SET 0xFE210004u

/* On entry of the frame of a menu. */
void volume_bars_menu(const MenuAddresses *menus, const SkipAddresses *painter);
void volume_bars_draw(void);
void volume_bars_set(void);

#endif
