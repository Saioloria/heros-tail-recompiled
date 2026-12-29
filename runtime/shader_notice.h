#ifndef HEROS_TAIL_SHADER_NOTICE_H
#define HEROS_TAIL_SHADER_NOTICE_H

/* A small line at the top of the game while shaders are made, with how far that is. */

#include <stdint.h>

#include "skip.h"

/* After the interface was drawn by this painter. */
void shader_notice_paint(const SkipAddresses *game, uint32_t painter);

#endif
