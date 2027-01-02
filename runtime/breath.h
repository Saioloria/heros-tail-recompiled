#ifndef HEROS_TAIL_BREATH_H
#define HEROS_TAIL_BREATH_H

/* Spyro breathes on for as long as the button is held. The original takes a breath in between (docs/game-notes/controls.md#breathing). */

#include <stdint.h>

typedef struct {
    uint32_t figure;        /* points to the one that is played */
    uint32_t held;          /* whether the button for an action is down */
    uint32_t animate;       /* gives a figure another animation */
    uint32_t frame_time;    /* the length of a frame in sixtieths */
} BreathAddresses;

/* On entry of the frame of fire, water and ice, and of that of lightning. */
void breath_frame(const BreathAddresses *game);
void breath_lightning(const BreathAddresses *game);
/* On entry of the function for the state in which Spyro stands and breathes. */
void breath_pose(const BreathAddresses *game);

#endif
