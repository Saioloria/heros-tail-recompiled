#ifndef HEROS_TAIL_SUN_H
#define HEROS_TAIL_SUN_H

/* Where the sun stands in each level, its map, which a thread makes when the level is loaded, and which pieces of the level are
 * in the game's memory, by whose places the renderer knows them. Beside the level that is played others are loaded and seen. */

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t archives;          /* the list of loaded archives */
    uint32_t maps, map_count;   /* the levels, and how many there are */
    uint32_t number;            /* of the one that is played */
} LevelAddresses;

/* Before the game starts. */
void sun_use_disc(const char *game_folder);
/* The game's thread, once a frame. */
void sun_frame(const LevelAddresses *game);
/* Whether something is lit and nothing waits for it. Any thread. */
bool sun_is_ready(void);

#endif
