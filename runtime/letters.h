#ifndef HEROS_TAIL_LETTERS_H
#define HEROS_TAIL_LETTERS_H

/* The font that is built into the program, for the launcher and for the letters on buttons in the game. */

#include <stddef.h>

#include "stb_truetype.h"

/* NULL when it cannot be read. */
const stbtt_fontinfo *letters_font(void);

#endif
