#include "look.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "commands.h"
#include "known_shaders.h"
#include "look_shaders.h"
#include "passes.h"
#include "shader_compiler.h"
#include "shape.h"
#include "surfaces.h"

/* As in LOOK_VIEW. */
typedef struct {
    float right[4], up[4], ahead[4], eye[4], old_right[4], old_up[4], old_ahead[4], old_eye[4];
    float lens[4], size[4], fog[4], shade[4], more[4];
} View;

typedef enum { DRAW_DISTANCE, DRAW_CORNERS_LOW, DRAW_CORNERS_HIGH, DRAW_STEADY, DRAW_CALM, DRAWS } Draw;

static const SDL_GPUTextureFormat of_distance = SDL_GPU_TEXTUREFORMAT_R32_FLOAT, of_light = SDL_GPU_TEXTUREFORMAT_R8_UNORM,
                                  of_history = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;

static SDL_GPUDevice *device;
static GpuLook look;
static SDL_AtomicInt ready;
static SDL_GPUShader *all_of_it, *shade;
static SDL_GPUGraphicsPipeline *pipelines[DRAWS];
static SDL_GPUSampler *nearest;

/* The small pictures. Of the light there is that of the frame before too. */
static struct { SDL_GPUTexture *distances, *corners, *steady[2], *calm; uint32_t width, height; } small;
static int newest;
static ShapeCamera before;
static uint32_t number, last_number;
static uint32_t frame;

static SDL_GPUGraphicsPipeline *make(SDL_GPUShader *pixel, SDL_GPUTextureFormat format)
{
    const SDL_GPUColorTargetDescription target = { .format = format };
    const SDL_GPUGraphicsPipelineCreateInfo info = {
        .vertex_shader = all_of_it, .fragment_shader = pixel, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .target_info = { .color_target_descriptions = &target, .num_color_targets = 1 }
    };
    SDL_GPUGraphicsPipeline *made = pixel && all_of_it ? SDL_CreateGPUGraphicsPipeline(device, &info) : NULL;

    if (!made)
        fprintf(stderr, "[STYLE] %s\n", SDL_GetError());
    return made;
}

static SDL_GPUGraphicsPipeline *make_from(const char *source, uint32_t samplers, SDL_GPUTextureFormat format)
{
    return make(shader_compile(device, SDL_GPU_SHADERSTAGE_FRAGMENT, source, samplers, 1), format);
}

static SDL_GPUGraphicsPipeline *make_corners(int planes, int steps)
{
    char *source = NULL;
    SDL_GPUGraphicsPipeline *made;

    if (SDL_asprintf(&source, look_corners, planes, steps) < 0)
        return NULL;
    made = make_from(source, 1, of_light);
    SDL_free(source);
    return made;
}

/* On a thread of its own: the game would stand still for as long as it takes. */
static int SDLCALL make_all(void *unused)
{
    const SDL_GPUSamplerCreateInfo info = { .min_filter = SDL_GPU_FILTER_NEAREST };

    (void)unused;
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    nearest = SDL_CreateGPUSampler(device, &info);
    all_of_it = shader_compile(device, SDL_GPU_SHADERSTAGE_VERTEX,
        "#version 450\n"
        "void main() {\n"
        "    gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0);\n"
        "}\n", 0, 0);
    pipelines[DRAW_DISTANCE] = make_from(look_distance, 1, of_distance);
    pipelines[DRAW_CORNERS_LOW] = make_corners(1, 5);
    pipelines[DRAW_CORNERS_HIGH] = make_corners(2, 6);
    pipelines[DRAW_STEADY] = make_from(look_steady, 3, of_history);
    pipelines[DRAW_CALM] = make_from(look_calm, 1, of_history);
    shade = shader_compile(device, SDL_GPU_SHADERSTAGE_FRAGMENT, look_shade, 3, 1);
    SDL_SetAtomicInt(&ready, true);
    return 0;
}

/* From the start on, whatever the style, so that one can change to it at once. */
void look_start(SDL_GPUDevice *gpu)
{
    SDL_Thread *thread;

    device = gpu;
    thread = SDL_CreateThread(make_all, "style", NULL);
    if (thread)
        SDL_DetachThread(thread);
    else
        make_all(NULL);
}

static int is_ready(void)
{
    if (!SDL_GetAtomicInt(&ready) || !shade || !nearest)
        return 0;
    for (int i = 0; i < DRAWS; i++)
        if (!pipelines[i])
            return 0;
    return 1;
}

void look_set(const GpuLook *wanted)
{
    look = *wanted;
    shape_want(look.light != 0);
}

static SDL_GPUTexture *make_picture(SDL_GPUTextureFormat format)
{
    const SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = small.width, .height = small.height, .layer_count_or_depth = 1, .num_levels = 1
    };
    SDL_GPUTexture *made = SDL_CreateGPUTexture(device, &info);

    if (!made)
        fprintf(stderr, "[STYLE] no picture of %u x %u: %s\n", small.width, small.height, SDL_GetError());
    return made;
}

static int make_pictures(uint32_t width, uint32_t height)
{
    if (small.calm && small.width == width && small.height == height)
        return 1;
    commands_release(small.distances);
    commands_release(small.corners);
    commands_release(small.steady[0]);
    commands_release(small.steady[1]);
    commands_release(small.calm);
    small.width = width;
    small.height = height;
    small.distances = make_picture(of_distance);
    small.corners = make_picture(of_light);
    small.steady[0] = make_picture(of_history);
    small.steady[1] = make_picture(of_history);
    small.calm = make_picture(of_history);
    last_number = 0;
    return small.distances && small.corners && small.steady[0] && small.steady[1] && small.calm;
}

static void copy3(float to[4], const float from[3])
{
    memcpy(to, from, 3 * sizeof *from);
    to[3] = 0;
}

static void read_view(View *view, const Shape *shape, uint32_t step)
{
    static int shows = -1;
    const ShapeCamera *now = &shape->camera, *old = &before;
    const float *fog = now->fog_color;
    const float brightest = SDL_max(SDL_max(fog[0], fog[1]), SDL_max(fog[2], 0.05f));

    if (shows < 0)
        shows = getenv("HT_STYLE_SHOW") != NULL;
    copy3(view->right, now->right);
    copy3(view->up, now->up);
    copy3(view->ahead, now->ahead);
    copy3(view->eye, now->eye);
    copy3(view->old_right, old->right);
    copy3(view->old_up, old->up);
    copy3(view->old_ahead, old->ahead);
    copy3(view->old_eye, old->eye);
    memcpy(view->lens, (const float[4]){ now->wide, now->high, old->wide, old->high }, sizeof view->lens);
    memcpy(view->size, (const float[4]){ (float)small.width, (float)small.height, (float)shape->width, (float)shape->height }, sizeof view->size);
    memcpy(view->fog, now->fog, sizeof view->fog);
    /* The colour of the level's haze is in its shadows too, never black. */
    for (int i = 0; i < 3; i++)
        view->shade[i] = 0.26f + 0.18f * fog[i] / brightest;
    view->shade[3] = 1;
    memcpy(view->more, (const float[4]){ (float)(frame % 1024), last_number && last_number + 1 == number, (float)step, (float)shows }, sizeof view->more);
}

/* Fills a picture of the size of the small ones. */
static void draw(Draw what, SDL_GPUTexture *into, const View *view, SDL_GPUTexture *const *from, uint32_t count)
{
    const Targets target = { .color = into, .clear_color = 1 };
    SDL_GPUTextureSamplerBinding textures[4];

    passes_target(&target);
    for (uint32_t i = 0; i < count; i++) {
        textures[i] = (SDL_GPUTextureSamplerBinding){ from[i], nearest };
        passes_reads(from[i]);
    }
    pass_viewport((float)small.width, (float)small.height);
    pass_scissor((SDL_Rect){ 0, 0, (int)small.width, (int)small.height });
    pass_pipeline(pipelines[what], 0);
    pass_pixel_data(view, sizeof *view);
    pass_textures(textures, count);
    pass_draw(3);
}

/* At the end of the pass that drew the world, with all its samples: that way they need not be loaded again. */
static void multiply(const Shape *shape, Surface *depth, const View *view)
{
    enum { TARGET_COLOR = 0x0306, SOURCE_COLOR = 0x0300, ADD = 0x8006 };
    const SDL_GPUTextureSamplerBinding textures[3] = { { small.calm, nearest }, { shape->depth, nearest }, { shape->kinds, nearest } };
    PipelineState state;

    memset(&state, 0, sizeof state);
    state.vertex = all_of_it;
    state.pixel = shade;
    state.primitive = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    state.has_depth = 1;
    state.samples = surfaces_samples();
    state.color_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
    state.blend = view->more[3] == 0;
    state.blend_source = state.blend ? TARGET_COLOR : 0;
    state.blend_target = state.blend ? SOURCE_COLOR : 0;
    state.blend_equation = state.blend ? ADD : 0;
    passes_target(&(Targets){ .color = surface_target(shape->world, 1), .depth = surface_target(depth, 1) });
    passes_reads(small.calm);
    passes_reads(shape->depth);
    passes_reads(shape->kinds);
    pass_viewport((float)shape->width, (float)shape->height);
    pass_scissor((SDL_Rect){ 0, 0, (int)shape->width, (int)shape->height });
    pass_pipeline(known_pipeline(&state), 0);
    pass_pixel_data(view, sizeof *view);
    pass_textures(textures, 3);
    pass_draw(3);
}

void look_over_world(void)
{
    const Shape *shape;
    uint32_t step;
    View view;

    if (!shape_waits() || !is_ready())
        return;
    shape = shape_done();
    if (!shape || !shape->world_depth)
        return;
    frame++;
    number++;
    /* About as many small pixels at every resolution. */
    step = look.light > 1 ? (2 * surface_scale(shape->world) + 2) / 3 : surface_scale(shape->world) + 1;
    if (!make_pictures((shape->width + step - 1) / step, (shape->height + step - 1) / step))
        return;
    read_view(&view, shape, step);
    draw(DRAW_DISTANCE, small.distances, &view, &shape->depth, 1);
    draw(look.light > 1 ? DRAW_CORNERS_HIGH : DRAW_CORNERS_LOW, small.corners, &view, &small.distances, 1);
    draw(DRAW_STEADY, small.steady[!newest], &view, (SDL_GPUTexture *const[]){ small.corners, small.distances, small.steady[newest] }, 3);
    newest = !newest;
    draw(DRAW_CALM, small.calm, &view, &small.steady[newest], 1);
    multiply(shape, shape->world_depth, &view);
    before = shape->camera;
    last_number = number;
}
