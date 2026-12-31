#ifndef HT_GPU_SHADER_LIST_H
#define HT_GPU_SHADER_LIST_H

#include <stddef.h>

/* What the game is known to draw with (listed_draws.h), so that its shaders are there before anybody has played. */

/* Takes the vertex programs out of the player's default.xbe. */
void shader_list_open(const void *xbe, size_t size);
/* Has everything on the list made ahead, as it is drawn on the disc and with these parts of a style. */
void shader_list_learn(int sun, int light, int water);
/* And what follows from the list by the rules of the game, with any style. */
void shader_list_learn_rest(void);

#endif
