#include "surfaces.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "commands.h"
#include "guest.h"
#include "hash.h"
#include "known_shaders.h"
#include "nv2a.h"
#include "passes.h"
#include "pipelines.h"
#include "shader_compiler.h"
#include "timing.h"

extern uint32_t nv2a_resolve(uint32_t offset);

enum { SURFACES = 32, KEEP_SAMPLES = 120 /* frames */ };

static const SDL_GPUTextureFormat color_format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
static SDL_GPUTextureFormat depth_format;
static SDL_GPUDevice *device;
static uint32_t scale = 1;
static SDL_GPUSampleCount sample_count = SDL_GPU_SAMPLECOUNT_1;
static Surface surfaces[SURFACES];
static uint32_t frame = 1;

void surfaces_start(SDL_GPUDevice *gpu)
{
    device = gpu;
    /* Floats: the 1 / w of a W buffer comes close to 0, where whole numbers are far too coarse. */
    depth_format = SDL_GPUTextureSupportsFormat(gpu, SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT,
                                                SDL_GPU_TEXTURETYPE_2D,
                                                SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
                   ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT
                   : SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT;
    if (depth_format != SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT)
        fprintf(stderr, "[GPU] no depth buffer of floats on this card: surfaces close to each other will flicker\n");
}

SDL_GPUSampleCount surfaces_supported(uint32_t samples)
{
    SDL_GPUSampleCount count = samples >= 8 ? SDL_GPU_SAMPLECOUNT_8
                             : samples >= 4 ? SDL_GPU_SAMPLECOUNT_4
                             : samples >= 2 ? SDL_GPU_SAMPLECOUNT_2 : SDL_GPU_SAMPLECOUNT_1;

    while (count > SDL_GPU_SAMPLECOUNT_1
           && !(SDL_GPUTextureSupportsSampleCount(device, color_format, count)
                && SDL_GPUTextureSupportsSampleCount(device, depth_format, count)))
        count--;
    return count;
}

uint32_t surface_scale(const Surface *surface)
{
    return surface->fixed ? 1 : scale;
}

SDL_GPUSampleCount surfaces_samples(void)
{
    return sample_count;
}

SDL_GPUTextureFormat surfaces_depth_format(void)
{
    return depth_format;
}

typedef enum { PICTURE, DEPTH, SAMPLES } Kind;

static SDL_GPUTexture *create(uint32_t width, uint32_t height, Kind kind)
{
    const SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = kind == DEPTH ? depth_format : color_format,
        .usage = kind == DEPTH ? SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET
               : kind == SAMPLES ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET
                                 : SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = width, .height = height, .layer_count_or_depth = 1, .num_levels = 1,
        .sample_count = kind == PICTURE ? SDL_GPU_SAMPLECOUNT_1 : sample_count
    };
    SDL_GPUTexture *texture = SDL_CreateGPUTexture(device, &info);

    if (!texture) {
        fprintf(stderr, "[GPU] no surface of %ux%u: %s\n", width, height, SDL_GetError());
        abort();
    }
    return texture;
}

static void blit(SDL_GPUTexture *from, SDL_GPUBlitRegion source, SDL_GPUTexture *to,
                 SDL_GPUBlitRegion target)
{
    SDL_GPUBlitInfo info = {
        .source = source, .destination = target, .load_op = SDL_GPU_LOADOP_LOAD,
        .filter = SDL_GPU_FILTER_LINEAR
    };

    info.source.texture = from;
    info.destination.texture = to;
    SDL_BlitGPUTexture(commands_buffer(), &info);
}

/* One triangle that covers the whole target. */
static SDL_GPUShader *all_of_it(void)
{
    static SDL_GPUShader *vertex;

    if (!vertex)
        vertex = shader_compile(device, SDL_GPU_SHADERSTAGE_VERTEX,
            "#version 450\n"
            "void main() {\n"
            "    gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0,\n"
            "                       gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0);\n"
            "}\n", 0, 0);
    return vertex;
}

#ifdef __ANDROID__
/* Adreno's driver leaves out a pass without a draw, and with it the picture it should make of the samples. This
 * one writes no colour. */
static void draw_nothing(void)
{
    static SDL_GPUShader *pixel;
    PipelineState state;

    if (!pixel)
        pixel = shader_compile(device, SDL_GPU_SHADERSTAGE_FRAGMENT,
            "#version 450\n"
            "layout(location = 0) out vec4 result;\n"
            "void main() { result = vec4(0.0); }\n", 0, 0);
    if (!all_of_it() || !pixel)
        return;
    memset(&state, 0, sizeof state);
    state.vertex = all_of_it();
    state.pixel = pixel;
    state.primitive = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    state.samples = sample_count;
    pass_pipeline(known_pipeline(&state), 0);
    pass_draw(3);
}
#endif

/* Fills a target of this size with a picture that is `times` as large, every sample with the colour of its pixel. */
static void fill(SDL_GPUTexture *filled, uint32_t width, uint32_t height, SDL_GPUSampleCount samples,
                 SDL_GPUTexture *picture, int32_t times)
{
    static SDL_GPUShader *pixel;
    static SDL_GPUSampler *sampler;
    const SDL_GPUSamplerCreateInfo nearest = { .min_filter = SDL_GPU_FILTER_NEAREST };
    /* All of it is written: a clear is cheaper than what was there. */
    const Targets target = { .color = filled, .clear_color = 1 };
    const int32_t size[4] = { times };
    PipelineState state;

    if (!pixel) {
        pixel = shader_compile(device, SDL_GPU_SHADERSTAGE_FRAGMENT,
            "#version 450\n"
            "layout(set = 2, binding = 0) uniform sampler2D picture;\n"
            "layout(std140, set = 3, binding = 0) uniform Size { ivec4 size; };\n"
            "layout(location = 0) out vec4 result;\n"
            "void main() {\n"
            "    vec4 sum = vec4(0.0);\n"
            "    for (int y = 0; y < size.x; y++)\n"
            "        for (int x = 0; x < size.x; x++)\n"
            "            sum += texelFetch(picture, ivec2(gl_FragCoord.xy) * size.x + ivec2(x, y), 0);\n"
            "    result = sum / float(size.x * size.x);\n"
            "}\n", 1, 1);
        sampler = SDL_CreateGPUSampler(device, &nearest);
    }
    if (!all_of_it() || !pixel)
        return;
    memset(&state, 0, sizeof state);
    state.vertex = all_of_it();
    state.pixel = pixel;
    state.primitive = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    state.color_mask = 0xF;
    state.samples = samples;
    passes_target(&target);
    passes_reads(picture);
    pass_viewport((float)width, (float)height);
    pass_scissor((SDL_Rect){ 0, 0, (int)width, (int)height });
    pass_pipeline(known_pipeline(&state), 0);
    pass_pixel_data(0, size, sizeof size);
    pass_textures(&(SDL_GPUTextureSamplerBinding){ picture, sampler }, 1);
    pass_draw(3);
}

SDL_GPUTexture *surface_target(Surface *surface, int keep)
{
    const uint32_t width = surface->width * surface_scale(surface), height = surface->height * surface_scale(surface);

    if (surface->depth || sample_count == SDL_GPU_SAMPLECOUNT_1)
        return surface->picture;
    if (!surface->samples) {
        surface->samples = create(width, height, SAMPLES);
        surface->state = PICTURE_NEWER;
    }
    if (surface->state == SAME && keep && passes_dropped(surface->samples)) {
        passes_keep(surface->samples);
        surface->state = PICTURE_NEWER;
    }
    if (surface->state == PICTURE_NEWER && keep)
        fill(surface->samples, width, height, sample_count, surface->picture, 1);
    surface->state = SAMPLES_NEWER;
    return surface->samples;
}

SDL_GPUTexture *surface_picture(Surface *surface)
{
    if (surface->state == SAMPLES_NEWER) {
#ifdef __ANDROID__
        passes_target(&(Targets){ .color = surface->samples });
        draw_nothing();
#endif
        passes_resolve(surface->samples, surface->picture);
        surface->state = SAME;
    }
    return surface->picture;
}

SDL_GPUTexture *surface_average(Surface *surface)
{
    SDL_GPUTexture *picture = surface_picture(surface);

    if (surface_scale(surface) == 1)
        return picture;
    if (!surface->average)
        surface->average = create(surface->width, surface->height, PICTURE);
    fill(surface->average, surface->width, surface->height, SDL_GPU_SAMPLECOUNT_1, picture, (int32_t)scale);
    return surface->average;
}

SDL_GPUTexture *surface_picture_to_change(Surface *surface)
{
    surface_picture(surface);
    surface->state = surface->samples ? PICTURE_NEWER : SAME;
    return surface->picture;
}

static void release_samples(Surface *surface)
{
    surface_picture(surface);
    commands_release(surface->samples);
    surface->samples = NULL;
    surface->state = SAME;
}

static void clear_new_depth(const Surface *surface)
{
    passes_target(&(Targets){ .depth = surface->picture, .clear_depth = 1, .clear_stencil = 1 });
}

/* The card does not know of an upload before commands_flush(). */
static void release_upload(Surface *surface)
{
    if (!surface->upload)
        return;
    if (surface->uploaded == commands_number())
        commands_flush();
    commands_release(surface->upload);
    surface->upload = NULL;
}

static void release(Surface *surface)
{
    release_upload(surface);
    commands_release(surface->picture);
    commands_release(surface->samples);
    commands_release(surface->average);
    memset(surface, 0, sizeof *surface);
}

static Surface *free_place(void)
{
    Surface *oldest = &surfaces[0];

    for (int i = 0; i < SURFACES; i++) {
        if (!surfaces[i].picture)
            return &surfaces[i];
        if (surfaces[i].used < oldest->used)
            oldest = &surfaces[i];
    }
    release(oldest);
    return oldest;
}

/* Colours stay, depth starts anew. */
static void change_scale(Surface *surface, uint32_t from, uint32_t to)
{
    const uint32_t width = surface->width, height = surface->height;
    SDL_GPUTexture *old = surface->picture;

    surface->picture = create(width * to, height * to, surface->depth ? DEPTH : PICTURE);
    if (surface->depth)
        clear_new_depth(surface);
    else
        blit(old, (SDL_GPUBlitRegion){ .w = width * from, .h = height * from },
             surface->picture, (SDL_GPUBlitRegion){ .w = width * to, .h = height * to });
    commands_release(old);
}

void surfaces_change(uint32_t new_scale, uint32_t samples)
{
    const SDL_GPUSampleCount new_count = surfaces_supported(samples);
    const uint32_t old_scale = scale;

    if (new_scale == scale && new_count == sample_count)
        return;
    for (int i = 0; i < SURFACES; i++)
        if (surfaces[i].picture)
            release_samples(&surfaces[i]);
    scale = new_scale;
    sample_count = new_count;
    for (int i = 0; i < SURFACES; i++) {
        Surface *surface = &surfaces[i];

        if (surface->picture && (surface->depth || (scale != old_scale && !surface->fixed)))
            change_scale(surface, old_scale, scale);
    }
}

static void grow(Surface *surface, uint32_t height)
{
    SDL_GPUTexture *old = surface_picture(surface);
    const uint32_t times = surface_scale(surface);
    const SDL_GPUBlitRegion all = { .w = surface->width * times, .h = surface->height * times };

    release_samples(surface);
    commands_release(surface->average);
    surface->average = NULL;
    surface->picture = create(surface->width * times, height * times,
                              surface->depth ? DEPTH : PICTURE);
    surface->height = height;
    if (surface->depth) {
        clear_new_depth(surface);
    } else {
        blit(old, all, surface->picture, all);
        surface->checked = 0;
        release_upload(surface);
    }
    commands_release(old);
}

static Surface *find_or_create(const Surface *wanted)
{
    Surface *surface;

    for (int i = 0; i < SURFACES; i++) {
        surface = &surfaces[i];
        if (!surface->picture || surface->address != wanted->address
            || surface->depth != wanted->depth)
            continue;
        if (surface->pitch != wanted->pitch || surface->bytes != wanted->bytes
            || surface->swizzled != wanted->swizzled || surface->width != wanted->width) {
            release(surface);
            break;
        }
        if (surface->height < wanted->height)
            grow(surface, wanted->height);
        if (surface->fixed && !wanted->fixed) {
            release_samples(surface);
            surface->fixed = 0;
            change_scale(surface, 1, scale);
        }
        surface->used = frame;
        return surface;
    }
    surface = free_place();
    *surface = *wanted;
    surface->picture = create(surface->width * surface_scale(surface), surface->height * surface_scale(surface),
                              surface->depth ? DEPTH : PICTURE);
    surface->used = frame;
    if (surface->depth)
        clear_new_depth(surface);
    return surface;
}

static int read_shape(Surface *wanted, const uint32_t *reg)
{
    static int told;
    uint32_t format = REG(SET_SURFACE_FORMAT), vertical = REG(SET_SURFACE_CLIP_VERTICAL);

    /* D3D clears a swizzled texture as a linear one. The size in the format,
     * which only swizzled ones have, gives it away. */
    wanted->swizzled = (format >> 8 & 0xF) == 2
                       || (format >> 16 && (wanted->bytes << (format >> 16 & 0xF)) == wanted->pitch);
    if (wanted->swizzled) {
        wanted->width = 1u << (format >> 16 & 0xF);
        wanted->height = 1u << (format >> 24 & 0xF);
    } else {
        if (!wanted->bytes)
            return 0;
        wanted->width = wanted->pitch / wanted->bytes;
        wanted->height = (vertical & 0xFFFF) + (vertical >> 16);
    }
    if (format >> 12 & 0xF && !told++)
        fprintf(stderr, "[GPU] anti-aliased surfaces are not supported\n");
    return wanted->width && wanted->height && wanted->width <= 4096 && wanted->height <= 4096;
}

Surface *surface_color(const uint32_t *reg)
{
    enum { SCREEN = 640 };
    static const uint8_t bytes[16] = { 0, 2, 2, 2, 4, 4, 4, 4, 4, 1, 2 };
    Surface wanted = {
        .address = nv2a_resolve(REG(SET_SURFACE_COLOR_OFFSET)),
        .pitch = REG(SET_SURFACE_PITCH) & 0xFFFF,
        .bytes = bytes[REG(SET_SURFACE_FORMAT) & 0xF]
    };

    if (!REG(SET_SURFACE_COLOR_OFFSET) || !read_shape(&wanted, reg))
        return NULL;
    /* The glow is blurred by laying a picture over itself a pixel and a half apart. Many times larger, one would see
     * the single pictures. */
    wanted.fixed = !wanted.swizzled && wanted.width < SCREEN && !REG(SET_SURFACE_ZETA_OFFSET);
    return find_or_create(&wanted);
}

Surface *surface_depth(const uint32_t *reg)
{
    Surface wanted = {
        .address = nv2a_resolve(REG(SET_SURFACE_ZETA_OFFSET)),
        .pitch = REG(SET_SURFACE_PITCH) >> 16,
        .bytes = (REG(SET_SURFACE_FORMAT) >> 4 & 0xF) == 1 ? 2 : 4,
        .depth = 1
    };

    if (!REG(SET_SURFACE_ZETA_OFFSET) || !wanted.pitch || !read_shape(&wanted, reg))
        return NULL;
    return find_or_create(&wanted);
}

Surface *surface_at(uint32_t address, uint32_t pitch, uint32_t height)
{
    Surface wanted = { .address = address, .pitch = pitch, .height = height };

    for (int i = 0; i < SURFACES; i++) {
        Surface *surface = &surfaces[i];

        if (surface->picture && !surface->depth && !surface->swizzled
            && address >= surface->address
            && address < surface->address + surface->pitch * surface->height
            && (!pitch || (pitch == surface->pitch && address == surface->address)))
            return surface;
    }
    if (!pitch || !height)
        return NULL;
    wanted.bytes = pitch < 2 * 1024 ? 2 : 4;
    wanted.width = pitch / wanted.bytes;
    return find_or_create(&wanted);
}

Surface *surface_behind(const Texture *texture)
{
    int linear = texture_is_linear(texture->format);

    for (int i = 0; i < SURFACES; i++) {
        Surface *surface = &surfaces[i];

        if (!surface->picture || surface->address != texture->address || !surface->drawn)
            continue;
        if (surface->depth) {
            static int told;

            if (!told++)
                fprintf(stderr, "[GPU] a depth buffer used as a texture is not supported\n");
            continue;
        }
        if (surface->bytes != texture_texel_bytes(texture->format))
            continue;
        if (linear ? !surface->swizzled && surface->pitch == texture->pitch
                         && texture->height <= surface->height
                   : surface->swizzled && surface->width == texture->width
                         && surface->height == texture->height)
            return surface;
    }
    return NULL;
}

static const uint8_t *memory_behind(const Surface *surface, uint32_t *size)
{
    *size = surface->pitch * surface->height;
    if (surface->swizzled)
        *size = surface->width * surface->height * surface->bytes;
    return guest_memory(surface->address, *size);
}

/* Where what the game wrote itself goes on the card. */
static SDL_GPUBlitRegion written_area(uint32_t times, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    return (SDL_GPUBlitRegion){ .x = x * times, .y = y * times, .w = width * times, .h = height * times };
}

void surface_written(Surface *surface, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    Texture texture = {
        .format = surface->bytes == 4 ? TEXTURE_FORMAT_LIN_A8R8G8B8 : 0x11,
        .width = width, .height = height, .pitch = surface->pitch
    };
    SDL_GPUTextureRegion region = { .x = x, .y = y, .w = width, .h = height, .d = 1 };
    const SDL_GPUBlitRegion source = { .x = x, .y = y, .w = width, .h = height };
    uint32_t size;
    const uint8_t *data = memory_behind(surface, &size);
    uint64_t hash;
    uint32_t *room;

    if (!data || surface->bytes == 1)
        return;
    if (surface->swizzled)
        texture.format = surface->bytes == 4 ? TEXTURE_FORMAT_A8R8G8B8 : 0x05;
    if (!surface->upload)
        surface->upload = create(surface->width, surface->height, PICTURE);
    else if (surface->uploaded == commands_number())
        commands_flush();
    region.texture = surface->upload;
    room = commands_upload(&region, width * height * 4, width);
    if (!room)
        return;
    texture_decode(&texture, data + y * surface->pitch + x * surface->bytes, room);
    surface->uploaded = commands_number();
    blit(surface->upload, source, surface_picture_to_change(surface),
         written_area(surface_scale(surface), x, y, width, height));
    hash = hash_bytes(data, size, 0);
    if (hash != surface->hash)
        timing_moment(MOMENT_FILM, timing_start());
    surface->hash = hash;
    surface->checked = frame;
}

void surface_refresh(Surface *surface)
{
    uint32_t size;
    const uint8_t *data;

    if (surface->checked == frame || surface->depth)
        return;
    data = memory_behind(surface, &size);
    if (!data)
        return;
    if (!surface->checked || surface->hash != hash_bytes(data, size, 0))
        surface_written(surface, 0, 0, surface->width, surface->height);
    surface->checked = frame;
}

SDL_GPUTexture *surface_copy(Surface *surface)
{
    static SDL_GPUTexture *copy;
    static uint32_t width, height;      /* on the card */
    const uint32_t times = surface_scale(surface);
    const SDL_GPUTextureLocation source = { .texture = surface->picture };
    SDL_GPUTextureLocation target = { 0 };
    SDL_GPUCopyPass *pass;

    if (sample_count != SDL_GPU_SAMPLECOUNT_1)
        return surface_picture(surface);
    if (!copy || width != surface->width * times || height != surface->height * times) {
        if (copy)
            commands_release(copy);
        width = surface->width * times;
        height = surface->height * times;
        copy = create(width, height, PICTURE);
    }
    target.texture = copy;
    pass = SDL_BeginGPUCopyPass(commands_buffer());
    SDL_CopyGPUTextureToTexture(pass, &source, &target, width, height, 1, true);
    SDL_EndGPUCopyPass(pass);
    return copy;
}

uint32_t *surface_read(Surface *surface, uint32_t times)
{
    const uint32_t width = surface->width * times, height = surface->height * times;
    const uint32_t size = width * height * 4;
    const SDL_GPUTransferBufferCreateInfo info = {
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = size
    };
    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(device, &info);
    SDL_GPUTexture *copy = create(width, height, PICTURE);
    const SDL_GPUBlitRegion source = written_area(surface_scale(surface), 0, 0, surface->width, surface->height);
    const SDL_GPUBlitRegion target = { .w = width, .h = height };
    const SDL_GPUTextureRegion region = { .texture = copy, .w = width, .h = height, .d = 1 };
    const SDL_GPUTextureTransferInfo to = { .transfer_buffer = transfer };
    uint32_t *pixels = malloc(size);
    const void *mapped;
    const uint64_t start = timing_start();
    SDL_GPUCopyPass *pass;

    if (!transfer || !pixels) {
        free(pixels);
        return NULL;
    }
    blit(surface_picture(surface), source, copy, target);
    pass = SDL_BeginGPUCopyPass(commands_buffer());
    SDL_DownloadFromGPUTexture(pass, &region, &to);
    SDL_EndGPUCopyPass(pass);
    commands_finish();
    mapped = SDL_MapGPUTransferBuffer(device, transfer, false);
    if (mapped)
        memcpy(pixels, mapped, size);
    SDL_UnmapGPUTransferBuffer(device, transfer);
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    commands_release(copy);
    timing_end(TIME_READING, start);
    return pixels;
}

Surface *surface_number(int number)
{
    return surfaces[number].picture && !surfaces[number].depth ? &surfaces[number] : NULL;
}

int surfaces_count(void)
{
    return SURFACES;
}

void surfaces_next_frame(void)
{
    frame++;
    for (int i = 0; i < SURFACES; i++)
        if (surfaces[i].samples && surfaces[i].used + KEEP_SAMPLES < frame)
            release_samples(&surfaces[i]);
}
