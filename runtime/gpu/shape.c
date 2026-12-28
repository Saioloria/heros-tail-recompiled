#include "shape.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "commands.h"
#include "nv2a.h"
#include "passes.h"

enum { CAMERAS = 64, FIRST = 96, FOG = FIRST + 13 };

static SDL_GPUDevice *device;
static int wanted, anew = 1, drawn;
static Shape shape;

/* The matrices of this frame's draws and how many had each. The land has none of its own, so the most frequent is the camera's. */
static struct { float matrix[4][4], fog[4], fog_color[4]; uint32_t count; } cameras[CAMERAS];
static int camera_count, last_camera;

/* What the pass beside the others has already. */
static struct {
    SDL_GPUGraphicsPipeline *pipeline;
    float constants[VERTEX_CONSTANTS][4];
    VertexUniforms vertex;
    PixelUniforms pixel;
    int constants_sent, vertex_sent, pixel_sent;
    uint32_t commands;
} bound;

void shape_start(SDL_GPUDevice *gpu)
{
    device = gpu;
}

void shape_want(int now)
{
    wanted = now;
    if (!now)
        drawn = 0;
}

int shape_wanted(void)
{
    return wanted;
}

void shape_begins(void)
{
    anew = 1;
    drawn = 0;
}

int shape_waits(void)
{
    return drawn;
}

static SDL_GPUTexture *make_target(uint32_t width, uint32_t height, SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage)
{
    const SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = usage | SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = width, .height = height, .layer_count_or_depth = 1, .num_levels = 1
    };
    SDL_GPUTexture *made = SDL_CreateGPUTexture(device, &info);

    if (!made)
        fprintf(stderr, "[STYLE] this card cannot keep the shape of the world: %s\n", SDL_GetError());
    return made;
}

static int make_targets(const Surface *world)
{
    const uint32_t width = world->width * surface_scale(world), height = world->height * surface_scale(world);

    if (shape.depth && shape.kinds && shape.width == width && shape.height == height)
        return 1;
    commands_release(shape.depth);
    commands_release(shape.kinds);
    shape.depth = make_target(width, height, (SDL_GPUTextureFormat)SHAPE_DEPTH_FORMAT, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET);
    shape.kinds = make_target(width, height, (SDL_GPUTextureFormat)SHAPE_KIND_FORMAT, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    shape.width = width;
    shape.height = height;
    wanted &= shape.depth && shape.kinds;
    return wanted;
}

/* How long a mesh is in its longest direction. It is looked at once, and again when something else lies at its address. */
static float length_of_mesh(const Nv2aRawBatch *batch)
{
    enum { KNOWN = 4096 };
    static struct { uint32_t offset, count; float first, length; } known[KNOWN];
    const uint32_t offset = batch->attributes[0].offset, at = (offset / 24 * 31 + batch->indices[0] * 7 + batch->count) % KNOWN;
    float low, high, first, length = 0;

    if (!vertices_first(batch, 0, &first))
        return INFINITY;
    if (known[at].offset == offset && known[at].count == batch->count && known[at].first == first)
        return known[at].length;
    for (int axis = 0; axis < 3; axis++)
        if (vertices_span(batch, 0, axis, &low, &high))
            length = SDL_max(length, high - low);
    known[at].offset = offset;
    known[at].count = batch->count;
    known[at].first = first;
    known[at].length = length;
    return length;
}

/* Figures move with bones, whose numbers are input 5. Gems, eggs and whatever else lies about are small meshes. */
static WorldKind kind_of(const ShapeDraw *draw)
{
    enum { BONES = 1 << 5 };
    static const float small_things = 1.7f;

    if (draw->vertex->inputs & BONES)
        return KIND_FIGURE;
    return length_of_mesh(draw->batch) < small_things ? KIND_SMALL : KIND_LAND;
}

/* f = c13.x / w + c13.y goes to the chip, which makes bias + f * scale - 1 of it in its linear mode. */
static void count_camera(const ShapeDraw *draw)
{
    const float (*matrix)[4] = &draw->batch->constants[FIRST], *fog = draw->batch->constants[FOG];
    const VertexUniforms *uniforms = draw->vertex_uniforms;
    int i = last_camera;

    if (i >= camera_count || memcmp(cameras[i].matrix, matrix, sizeof cameras[i].matrix))
        for (i = 0; i < camera_count && memcmp(cameras[i].matrix, matrix, sizeof cameras[i].matrix); i++)
            continue;
    if (i == CAMERAS)
        return;
    if (i == camera_count) {
        memcpy(cameras[i].matrix, matrix, sizeof cameras[i].matrix);
        cameras[i].fog[0] = fog[0];
        cameras[i].fog[1] = fog[1];
        cameras[i].fog[2] = uniforms->fog[3] != 0 ? uniforms->fog[1] : 0;
        cameras[i].fog[3] = uniforms->fog[3] != 0 ? uniforms->fog[0] - 1 : 1;
        memcpy(cameras[i].fog_color, draw->pixel_uniforms->fog_color, sizeof cameras[i].fog_color);
        cameras[i].count = 0;
        camera_count++;
    }
    cameras[i].count++;
    last_camera = i;
}

void shape_draw(Surface *world, Surface *world_depth, const ShapeDraw *draw)
{
    PipelineState state = *draw->state;
    PixelState pixel;
    PixelUniforms uniforms = *draw->pixel_uniforms;
    SDL_GPUGraphicsPipeline *pipeline;
    const int holes = draw->pixel->alpha_func && draw->holes;

    if (!make_targets(world))
        return;
    memset(&pixel, 0, sizeof pixel);
    if (holes)
        pixel = *draw->pixel;
    pixel.every_sample = ONLY_KIND;
    state.samples = SDL_GPU_SAMPLECOUNT_1;
    state.has_depth = SHAPE_ALONE;
    state.stencil_test = state.stencil_func = state.stencil_fail = state.stencil_zfail = state.stencil_zpass = 0;
    state.stencil_read = state.stencil_write = 0;
    state.blend = state.blend_source = state.blend_target = state.blend_equation = 0;
    state.color_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G;
    uniforms.alpha_ref[1] = (float)kind_of(draw) / 255;
    pipeline = known_draw(draw->vertex, known_pixel(&pixel), &state, 0);
    if (!pipeline)
        return;
    passes_beside(shape.kinds, shape.depth, anew);
    if (anew) {
        camera_count = last_camera = 0;
        shape.world = world;
        shape.world_depth = world_depth;
    }
    if (anew || bound.commands != commands_number()) {
        const SDL_Rect all = { 0, 0, (int)shape.width, (int)shape.height };

        pass_viewport((float)shape.width, (float)shape.height);
        pass_scissor(all);
        bound.pipeline = NULL;
        bound.constants_sent = bound.vertex_sent = bound.pixel_sent = 0;
        bound.commands = commands_number();
    }
    anew = 0;
    drawn = 1;
    count_camera(draw);
    if (pipeline != bound.pipeline)
        pass_pipeline(pipeline, 1);
    bound.pipeline = pipeline;
    if (!bound.constants_sent || memcmp(bound.constants, draw->batch->constants, sizeof bound.constants)) {
        memcpy(bound.constants, draw->batch->constants, sizeof bound.constants);
        pass_vertex_data(0, bound.constants, sizeof bound.constants);
        bound.constants_sent = 1;
    }
    if (!bound.vertex_sent || memcmp(&bound.vertex, draw->vertex_uniforms, sizeof bound.vertex)) {
        bound.vertex = *draw->vertex_uniforms;
        pass_vertex_data(1, &bound.vertex, sizeof bound.vertex);
        bound.vertex_sent = 1;
    }
    if (!bound.pixel_sent || memcmp(&bound.pixel, &uniforms, sizeof bound.pixel)) {
        bound.pixel = uniforms;
        pass_pixel_data(&bound.pixel, sizeof bound.pixel);
        bound.pixel_sent = 1;
    }
    if (holes && draw->texture_count)
        pass_textures(draw->textures, draw->texture_count);
    pass_draw_indexed(draw->range->vertex_offset, draw->range->index_offset, draw->range->wide, draw->range->index_count);
    passes_beside_ends();
}

static float length_of(const float v[3])
{
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

/* The columns of the matrix are x, y and w on the screen. Each is a direction in the world as long as the projection makes it,
 * and in its last row how far the eye is along it. */
static int read_camera(const float matrix[4][4], ShapeCamera *camera)
{
    static const int columns[3] = { 0, 1, 3 };
    float *const axes[3] = { camera->right, camera->up, camera->ahead };
    float size[3];

    memset(camera->eye, 0, sizeof camera->eye);
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++)
            axes[i][k] = matrix[k][columns[i]];
        size[i] = length_of(axes[i]);
        if (!(size[i] > 0))
            return 0;
        for (int k = 0; k < 3; k++)
            axes[i][k] /= size[i];
    }
    /* They stand at right angles to each other. */
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            camera->eye[k] -= axes[i][k] * matrix[3][columns[i]] / size[i];
    camera->wide = size[2] / size[0];
    camera->high = size[2] / size[1];
    return fabsf(size[2] / SHAPE_W - 1) < 0.01f;
}

const Shape *shape_done(void)
{
    int most = 0;

    drawn = 0;
    if (!camera_count)
        return NULL;
    for (int i = 1; i < camera_count; i++)
        if (cameras[i].count > cameras[most].count)
            most = i;
    if (!read_camera((const float (*)[4])cameras[most].matrix, &shape.camera))
        return NULL;
    memcpy(shape.camera.fog, cameras[most].fog, sizeof shape.camera.fog);
    memcpy(shape.camera.fog_color, cameras[most].fog_color, sizeof shape.camera.fog_color);
    return &shape;
}
