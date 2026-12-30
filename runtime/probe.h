#ifndef HEROS_TAIL_PROBE_H
#define HEROS_TAIL_PROBE_H

/* The way on which a computer is measured (measure.c): a figure runs it through a level, past water, trees and over a meadow. It is the
 * same each time, because all frames count as equally long however long they take. No saved game is touched. */

#include <stdbool.h>
#include <stdint.h>

typedef struct ProbeAddresses {
    uint32_t save;              /* points to what holds the place of a saved game */
    uint32_t empty;             /* the function that empties it for a new game */
    uint32_t maps, map_count;
} ProbeAddresses;

/* Before the frame of the title: goes from there into the level. */
void probe_title(const ProbeAddresses *game);
/* Once a frame, with the figure that is played or 0. */
void probe_frame(uint32_t figure);
/* Whether it holds the stick, and where to, each from -1 to 1. */
bool probe_walks(float *right, float *forward);
/* What a frame counts, in seconds, or `took`. */
float probe_length(float took);

/* The rest is for any thread. Whether the figure is there and can run. */
bool probe_is_there(void);
/* From its beginning, once more. */
void probe_run(void);
/* The best view on the way was reached: a moment for a picture. */
bool probe_has_view(void);
/* The same way as far as that, where everything stands still from then on, and whether that is so. */
void probe_pose(void);
bool probe_poses(void);
/* Since when its frames count, as SDL_GetTicksNS() has it, 0 for not yet. `over` once it has arrived. */
uint64_t probe_since(bool *over);

#endif
