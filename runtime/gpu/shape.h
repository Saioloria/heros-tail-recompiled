#ifndef HT_GPU_SHAPE_H
#define HT_GPU_SHAPE_H

/* The shape of the finished world: its depth with one sample a pixel, which a shader can read, what stands there, and the camera that saw it. What
 * writes depth in the world is drawn into it once more, but only while somebody wants it. */

#include <SDL3/SDL_gpu.h>

#include "known_shaders.h"
#include "nv2a_backend.h"
#include "surfaces.h"
#include "vertices.h"

/* The chip's w of a place is its distance times this (docs/game-notes/graphics.md#depth). */
#define SHAPE_W 16777.2f
enum { SHAPE_DEPTH_FORMAT = SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SHAPE_KIND_FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8_UNORM };

/* What stands at a place of the picture. Beside it, in green, is how bright its painted light is; a half is full. */
typedef enum { KIND_LAND, KIND_FIGURE, KIND_SMALL } WorldKind;

typedef struct {
    float right[3], up[3], ahead[3], eye[3];    /* in the world, the first three 1 long */
    float wide, high;                           /* how far one sees to the side and up at a distance of 1 */
    float fog[4];                               /* what is left of a colour is f = fog[0] / w + fog[1], then f * fog[2] + fog[3] */
    float fog_color[4];
} ShapeCamera;

typedef struct {
    Surface *world, *world_depth;               /* the picture it belongs to, and that one's own depth */
    SDL_GPUTexture *depth, *kinds;
    uint32_t width, height;                     /* on the card */
    ShapeCamera camera;
} Shape;

/* A draw as the renderer has it. */
typedef struct {
    const Nv2aRawBatch *batch;
    const VertexShader *vertex;
    const PipelineState *state;
    const PixelState *pixel;
    const VertexUniforms *vertex_uniforms;
    const PixelUniforms *pixel_uniforms;
    const SDL_GPUTextureSamplerBinding *textures;
    uint32_t texture_count;
    int holes;                                  /* something in the textures is transparent */
    const VertexRange *range;
} ShapeDraw;

void shape_start(SDL_GPUDevice *device);
void shape_want(int wanted);
int shape_wanted(void);

/* A frame begins with clearing its depth. */
void shape_begins(void);
void shape_draw(Surface *world, Surface *world_depth, const ShapeDraw *draw);
/* Whether something waits for shape_done(), and what it is then. NULL when no camera can be found in it. */
int shape_waits(void);
const Shape *shape_done(void);

#endif
