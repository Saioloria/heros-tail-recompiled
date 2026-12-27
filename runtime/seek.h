#ifndef HEROS_TAIL_SEEK_H
#define HEROS_TAIL_SEEK_H

#include <stdint.h>

/* For tests, once a frame: HT_FIGURE, HT_PLACE and HT_LEARNED (docs/development/testing.md). */
void seek_frame(uint32_t figure, uint32_t frame_time, uint32_t learned);
/* On entry of the function that lets an object live for a frame: HT_OBJECTS writes where it is whenever that changes. */
void seek_object(void);

#endif
