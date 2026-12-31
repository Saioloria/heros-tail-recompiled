#ifndef HEROS_TAIL_LINKS_H
#define HEROS_TAIL_LINKS_H

/* The pages of the project: its source code on GitHub and its server on Discord. In the title's menu each is a button at the lower left
 * and right. For the game they are the last rows of that menu, which it reaches with a controller, keys and the mouse (game_menu.c). */

#include <stdint.h>

#include "skip.h"

#define LINK_GITHUB_ADDRESS "https://github.com/fthomys/heros-tail-recompiled"
#define LINK_DISCORD_NAME "discord.gg/myfKsuTnYE"
#define LINK_DISCORD_ADDRESS "https://" LINK_DISCORD_NAME

typedef enum { LINK_GITHUB, LINK_DISCORD, LINKS } Link;

typedef struct { int x, y, w, h; } LinkPlace;
/* In the game's 640 by 480, and beside them in a wide picture. */
LinkPlace link_place(Link link);
/* In every frame in which the menu can be used; LINKS when another row is chosen. */
void links_shown(Link chosen);
/* After the interface was drawn by this painter. */
void links_paint(const SkipAddresses *game, uint32_t painter);
/* In the browser. */
void link_open(Link link);

#endif
