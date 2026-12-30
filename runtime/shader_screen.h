#ifndef HEROS_TAIL_SHADER_SCREEN_H
#define HEROS_TAIL_SHADER_SCREEN_H

/* What the window shows before the game runs, while its shaders are made (gpu/shader_list.h). The launcher has mostly had them made by
 * then, and the driver hands them over in no time. */

#include <SDL3/SDL_video.h>

/* On the window's thread, often. False once the game can begin. */
bool shader_screen_step(SDL_Window *window);
/* Somebody would rather play at once. The rest is made on the side then. */
void shader_screen_skip(void);

#endif
