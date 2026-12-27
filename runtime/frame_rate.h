#ifndef HEROS_TAIL_FRAME_RATE_H
#define HEROS_TAIL_FRAME_RATE_H

#include <stdint.h>

#include "game_library.h"

/* The game at the rate `frame-rate` names in place of the disc's 50 or 60, from one frame to the next
 * (docs/game-notes/program.md#the-length-of-a-frame). */

typedef struct FrameRateAddresses {
    uint32_t device;    /* points to the engine's device */
    uint32_t rates;     /* the rate, half of it, the one wanted, and what follows from the one measured */
} FrameRateAddresses;

enum { FRAME_RATE_UNLIMITED = 1000 };

/* What the translated code reads at the instructions of config/<version>.frames.json. */
extern FrameShare frame_share;

/* Once a frame on the game's thread. */
void frame_rate_frame(const FrameRateAddresses *game);
/* In place of the function that works out the length of a frame. */
void frame_rate_length(const FrameRateAddresses *game, uint32_t original);
/* In place of a function that lets a body fall for a frame. `fastest` is its speed in the end, 0 for what the body says. */
void frame_rate_fall(uint32_t original, float fastest);
/* On entry of the function that moves an object on: these callers do it in every frame by the way of a sixtieth of a second. */
void frame_rate_move(const uint32_t *callers, int count);
/* In place of the function that says how far a figure went in the last frame. */
void frame_rate_way(uint32_t original);
/* In place of Direct3D's GetDisplayFieldStatus. Only the film decoder asks for it: the count of blanks is its clock. */
void frame_rate_field_status(uint32_t original);

#endif
