#ifndef HEROS_TAIL_PROMPT_SHAPE_H
#define HEROS_TAIL_PROMPT_SHAPE_H

/* Keys and buttons as Kenney drew them, as lines. Each is a character of one of the fonts in third_party/kenney. */

#include <stdbool.h>
#include <stdint.h>

#include "button_shape.h"
#include "letters.h"

/* A square key is this large in the units of the fonts. */
enum { PROMPT_KEY = 984 };
enum { PROMPT_LINES = 1600, PROMPT_LOOPS = 96 };

/* `PROMPT_MARK` is what is meant of several parts, such as one button of the mouse. */
typedef enum { PROMPT_BODY, PROMPT_MARK, PROMPT_INK } PromptPart;

typedef struct {
    stbtt_vertex lines[PROMPT_LINES];
    int start[PROMPT_LOOPS + 1], loops;
    PromptPart part[PROMPT_LOOPS];
    int bodies;                 /* loops that are not ink */
    float low[2], high[2];      /* of these */
    uint32_t color;
} PromptShape;

/* 0xAARRGGBB */
#define PROMPT_DARK 0xFF17171Cu
#define PROMPT_RED 0xFFE73246u

/* False when the fonts cannot be read. */
bool prompt_shape(const ButtonWanted *wanted, PromptShape *shape);

#endif
