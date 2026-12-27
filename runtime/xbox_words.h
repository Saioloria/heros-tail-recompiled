#ifndef HEROS_TAIL_XBOX_WORDS_H
#define HEROS_TAIL_XBOX_WORDS_H

/* Four texts of the game ask not to turn off the Xbox, or name it otherwise (docs/game-notes/archives.md#texts-that-name-the-console).
 * That sentence becomes one of ours, all around it stays as the disc has it. */

#include <stdint.h>

#include "settings.h"

/* The text to show in place of one the game has found, the same one when it does not name the Xbox. */
uint32_t xbox_words_text(uint32_t number, uint32_t text, Language language);

#endif
