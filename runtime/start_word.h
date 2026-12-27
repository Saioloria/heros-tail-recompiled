#ifndef HEROS_TAIL_START_WORD_H
#define HEROS_TAIL_START_WORD_H

/* "START" is a word in the game's texts, where other buttons are pictures. It becomes one too, when the button is called
 * something else on the controller in use or a key does the same (docs/game-notes/archives.md#buttons-in-texts). */

#include <stdbool.h>
#include <stdint.h>

/* No text of either disc has this letter behind its ~, so that its row in the game's table can be for START. */
enum { START_LETTER = 'W' };

/* The text to show in place of one the game has found, the same one when it does not say START. */
uint32_t start_word_text(uint32_t number, uint32_t text);
/* Once a frame: whether it is a picture now. What is on the screen changes with it. */
void start_word_choose(bool picture);

#endif
