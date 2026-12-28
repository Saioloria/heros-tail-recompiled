#ifndef HEROS_TAIL_CAMERA_ROOM_H
#define HEROS_TAIL_CAMERA_ROOM_H

/* The game refuses to turn the camera behind a figure to where something is in the way
 * (docs/game-notes/controls.md#what-is-in-the-cameras-way). For the mouse it is told beforehand how near the camera has
 * to come, and then agrees. */

#include <stdbool.h>
#include <stdint.h>

/* 0 where they are not known: then the game decides as in the original. */
typedef struct {
    uint32_t ray;       /* the function that says how much of a way through the level is free */
    uint32_t push_out;  /* the function that says where the camera has to be so that it is in no object */
} CameraRoomAddresses;

/* Whether the camera is nearer to its figure than the game lets it come, or looks from higher above for want of room. */
bool camera_room_is_narrow(uint32_t camera);
/* In the camera's frame, before it turns by `turn` radians to `pitch`. Answers with the pitch it shall have, counted from
 * straight above like the others and not less than `highest`, or 0 when the game chooses that by itself. */
float camera_room_make(const CameraRoomAddresses *game, uint32_t camera, float turn, float pitch, float highest);
/* After the camera's frame. */
void camera_room_give_back(uint32_t camera);

#endif
