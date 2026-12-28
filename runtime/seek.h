#ifndef HEROS_TAIL_SEEK_H
#define HEROS_TAIL_SEEK_H

#include <stdint.h>

/* For tests, once a frame: HT_FIGURE, HT_PLACE and HT_LEARNED (docs/development/testing.md). */
void seek_frame(uint32_t figure, uint32_t frame_time, uint32_t learned);
/* How the game goes to another level (docs/game-notes/levels.md#from-one-to-another). */
typedef struct LevelChange {
    uint32_t ready, go, mode, maps, number;
} LevelChange;

/* Once a frame: writes down each level that begins, for whoever reads the log of a fault. HT_GO goes to others. */
void seek_level(const LevelChange *game);

/* On entry of the function that lets an object live for a frame: HT_OBJECTS writes where it is whenever that changes. */
void seek_object(void);
/* On entry of the function that starts an effect such as sparks or a splash: HT_OBJECTS writes which one, and from where in the code. */
void seek_effect(void);

/* While the title is there. HT_EXTRAS=1 unlocks everything that is found under Extras. */
void seek_extras(uint32_t unlocked);
/* While the shop or the atlas is there. HT_PADS=1 turns on every shop pad, for a teleport pass. */
void seek_pads(uint32_t places);

#endif
