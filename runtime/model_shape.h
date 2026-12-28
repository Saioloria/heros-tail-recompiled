#ifndef HEROS_TAIL_MODEL_SHAPE_H
#define HEROS_TAIL_MODEL_SHAPE_H

/* Small models like the coins and shapes the disc has for its buttons: a body with something carved into both of its
 * sides, in a few plain colours. Knows nothing of the game. */

#include <stdbool.h>
#include <stdint.h>

#include "letters.h"

typedef struct { float x, y; } ShapePoint;

/* Closed lines. One inside of another is a hole in it, one inside of a hole is solid again. */
enum { OUTLINE_POINTS = 640, OUTLINE_LOOPS = 40 };
typedef struct {
    ShapePoint at[OUTLINE_POINTS];
    int start[OUTLINE_LOOPS + 1], loops;
    uint32_t color[OUTLINE_LOOPS];
} Outline;

/* 0xAARRGGBB */
typedef struct { uint32_t face, bevel, side, wall; } ShapeColors;

typedef struct {
    Outline body, carved;       /* the colours of `carved` are those of its ground */
    float bevel;                /* how far the edge is broken, 0 for a sharp one */
    float half;                 /* of the thickness */
    float depth;                /* of what is carved */
    ShapeColors colors;
} Shape;

typedef struct { float place[3], normal[3]; uint32_t color; } ModelCorner;

enum { MODEL_CORNERS = 3000, MODEL_STRIP = 12000 };
typedef struct {
    ModelCorner corners[MODEL_CORNERS];
    uint16_t strip[MODEL_STRIP];        /* one strip of triangles, those without an area lie between its parts */
    int corner_count, strip_count;
    int triangles;                      /* with an area */
    bool full;                          /* something did not fit */
} Model;

void outline_begin(Outline *outline);
void outline_loop(Outline *outline, const ShapePoint *points, int count, uint32_t color);
/* A rectangle around x, y with round corners, or a circle, each corner in so many steps. */
void outline_round(Outline *outline, float x, float y, float w, float h, float round, int steps, uint32_t color);
/* The closed line of a character, made `size` times larger and moved. */
void outline_curve(Outline *outline, const stbtt_vertex *line, int count, float size, float x, float y, uint32_t color);
/* Leaves out what the loops from `first_loop` on do not need to stay as close as `near_enough` to their shape. */
void outline_simplify(Outline *outline, int first_loop, float near_enough);
/* A word around x, y, no wider than w and its capitals no higher than h. Returns its width, 0 for what the font does not
 * have. */
float outline_word(Outline *outline, const char *word, float x, float y, float w, float h, uint32_t color);
/* Only what lies on the right side of the line through a point stays of a loop without dents. */
int shape_cut(ShapePoint *points, int count, float x, float y, float right_x, float right_y);

void shape_build(const Shape *shape, Model *model);

#endif
