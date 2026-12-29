#ifndef HT_GPU_VERTICES_H
#define HT_GPU_VERTICES_H

#include <stdio.h>

#include <SDL3/SDL_gpu.h>

#include "../bounce.h"
#include "nv2a_backend.h"
#include "pipelines.h"

typedef struct {
    uint32_t vertex_offset, index_offset, index_count;
    int wide;                   /* 32-bit indices */
} VertexRange;

/* In place of `paint`: every corner stays as it is painted. */
extern const BounceCorner as_painted;

/* Copies a batch's vertices and indices to the card and fills the vertex part of the pipeline. 0
 * when there is nothing to draw. `own` are four bytes for each vertex as input 1, `paint` is for the
 * inputs 14 and 15; NULL for the game's. May
 * flush; after it nothing else may until the draw is recorded. */
int vertices_write(const Nv2aRawBatch *batch, uint32_t inputs, const uint8_t (*own)[4], const BounceCorner *paint, PipelineState *state,
                   VertexRange *range);

/* The next input of a pipeline, as vertices_write() lays them out: in the order of their locations, without gaps. */
void vertices_add_input(PipelineState *state, uint32_t location, SDL_GPUVertexElementFormat format);

/* From where to where the positions of a batch go along an axis, 0 when they are no plain numbers. */
int vertices_span(const Nv2aRawBatch *batch, int attribute, int axis, float *low, float *high);

/* An attribute of all vertices up to the last one a batch uses, as its program sees it. How many, 0 when `room` is too small. */
uint32_t vertices_numbers(const Nv2aRawBatch *batch, int attribute, float (*out)[4], uint32_t room);

/* The first four vertices of a batch as lines of text, with the attributes in `inputs`: colours as the four
 * bytes the program sees, everything else as numbers. */
void vertices_list(FILE *file, const Nv2aRawBatch *batch, uint32_t inputs);

#endif
