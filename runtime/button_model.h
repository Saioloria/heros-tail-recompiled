#ifndef HEROS_TAIL_BUTTON_MODEL_H
#define HEROS_TAIL_BUTTON_MODEL_H

/* The coin with the Y that floats over shop pads and over whoever can be talked to becomes the button or the key that
 * does it now (docs/game-notes/archives.md#floating-buttons). */

#include <stdint.h>

#include "gamepads.h"

/* Once a frame on the game's thread, with the file of panel.edb in memory, 0 while it is not loaded. */
void button_model_choose(uint32_t file, ButtonKind kind);

#endif
