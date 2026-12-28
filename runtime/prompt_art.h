#ifndef HEROS_TAIL_PROMPT_ART_H
#define HEROS_TAIL_PROMPT_ART_H

/* Pictures of Kenney's keys and buttons for the game's texts, sharp in every size. */

#include <stdbool.h>
#include <stdint.h>

#include "button_shape.h"

/* As key_art_make(). */
bool prompt_art_make(uint32_t *pixels, int times, const ButtonWanted *wanted, int *width, int *height);

#endif
