#ifndef HEROS_TAIL_BYTES_H
#define HEROS_TAIL_BYTES_H

/* Words of files as the Xbox writes them, lowest byte first and wherever they lie. */

#include <stdint.h>

static inline uint32_t word_at(const uint8_t *at)
{
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

static inline void put_word(uint8_t *at, uint32_t value)
{
    for (int i = 0; i < 4; i++)
        at[i] = (uint8_t)(value >> 8 * i);
}

#endif
