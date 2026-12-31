#ifndef HEROS_TAIL_SCREEN_TEXT_H
#define HEROS_TAIL_SCREEN_TEXT_H

/* Writes into the finished picture, in the game's font and its 640 by 480 (docs/game-notes/menus.md#text-on-the-screen). Only for the
 * painter that has the whole screen, once the interface was drawn; nothing happens for the others.
 *
 * `size` is 1 for the game's usual letters. Colours have red in the lowest byte, and 0x80 is full, in the highest one for how solid it is. */

#include <stdbool.h>
#include <stdint.h>

#include "skip.h"

enum { SCREEN_WHITE = 0x808080, SCREEN_TEXT_MOST = 64 };

bool screen_text_ready(const SkipAddresses *game, uint32_t painter);
/* From x, y on, with a dark edge unless something dark is behind it. */
void screen_text(const SkipAddresses *game, uint32_t painter, const char *what, int x, int y, float size, uint32_t color, bool edge);
/* How wide the line written last is. */
int screen_text_width(uint32_t painter, float size);
/* A line in the middle, up to 0x80 strong. */
void screen_text_middle(const SkipAddresses *game, uint32_t painter, const char *what, int y, float size, int strength);
/* The same for a sentence, in up to three lines that end above `bottom`. */
void screen_text_sentence(const SkipAddresses *game, uint32_t painter, const char *what, int bottom, int strength);
void screen_fill(const SkipAddresses *game, uint32_t painter, int x, int y, int w, int h, uint32_t color);

#endif
