#ifndef HEROS_TAIL_LIGHT_H
#define HEROS_TAIL_LIGHT_H

/* The lights the game itself has at this moment, of fire, magic and whatever else its scripts light up, for the renderer. */

#include <stdint.h>

/* The game's thread, once a frame. `scene` is where the game keeps the address of the scene that is played. */
void light_frame(uint32_t scene);

#endif
