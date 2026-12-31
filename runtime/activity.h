#ifndef HEROS_TAIL_ACTIVITY_H
#define HEROS_TAIL_ACTIVITY_H

/* What the player's Discord profile shows of the game: where they are, and in turn how much is done, the gems and the eggs. */

#include <stdint.h>

#include "saves.h"

typedef struct {
    uint32_t mode;              /* 3 while a level is played */
    uint32_t state;             /* the game that is played, as it stands in a saved one */
    uint32_t language;          /* the game's number of the one it speaks */
} ActivityAddresses;

/* Once a frame on the game's thread; looks only every few seconds. */
void activity_frame(const ActivityAddresses *game, const SaveAddresses *texts);

#endif
