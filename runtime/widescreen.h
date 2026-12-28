#ifndef HEROS_TAIL_WIDESCREEN_H
#define HEROS_TAIL_WIDESCREEN_H

#include <stdint.h>

/* The game's own wide mode shows more of the world to the left and right, but only for 16:9. This does it for any
 * shape. What lies flat on the picture gets its own shape back in the renderer (gpu/wide.c). */

/* The window's thread: width over height of the picture. */
void widescreen_set(float shape);
/* How far the picture reaches over each side of the game's 640 pixels. */
int widescreen_beside(void);

/* In place of the game's function that makes a camera's matrices. `display` holds the engine's object that knows how
 * large the picture is. */
void widescreen_camera(uint32_t original, uint32_t display);

/* In place of the one that answers whether a place can be seen. Gems ask it, and it only knows 4:3. */
void widescreen_sees(uint32_t original);

/* In place of the one that answers whether a ball can be seen, by which things of the map are left out. It does so too
 * early at the edges, and the earlier the wider the picture. */
void widescreen_ball(uint32_t original);

/* In place of the two functions that draw parts of the display, such as the gems: what is at the sides goes to the
 * edges. */
void widescreen_part(uint32_t original);

/* In place of the one that answers where a place of the world is on the screen. The display uses it for flat things. */
void widescreen_point(uint32_t original);

#endif
