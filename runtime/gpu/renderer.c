#include "gpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "commands.h"
#include "glows.h"
#include "grass.h"
#include "guest.h"
#include "hash.h"
#include "known_shaders.h"
#include "lamps.h"
#include "nv2a.h"
#include "nv2a_backend.h"
#include "passes.h"
#include "pipelines.h"
#include "shader_compiler.h"
#include "shader_list.h"
#include "shaders.h"
#include "sunlight.h"
#include "surfaces.h"
#include "texture_packs.h"
#include "textures.h"
#include "timing.h"
#include "vertices.h"
#include "water.h"
#include "wide.h"

static SDL_GPUDevice *device;

/* What the open pass already has. */
static struct {
    uint32_t pass;              /* its number */
    SDL_GPUGraphicsPipeline *pipeline, *mirrored;
    SDL_Rect scissor;
    SDL_FColor blend_color;
    uint8_t stencil_ref;
    int constants_sent, vertex_sent, pixel_sent;
    float constants[VERTEX_CONSTANTS][4];
    VertexUniforms vertex;
    PixelUniforms pixel;
    int sun_vertex_sent, sun_pixel_sent, lamps_sent, sun_slot;
    SunVertex sun_vertex;
} bound;

/* Says once that the game uses something the renderer does not do. */
static void missing(const char *what)
{
    static const char *told[32];

    for (int i = 0; i < 32; i++) {
        if (told[i] == what)
            return;
        if (!told[i]) {
            told[i] = what;
            fprintf(stderr, "[GPU] %s is not supported\n", what);
            return;
        }
    }
}

static const VertexShader *vertex_shader(const Nv2aRawBatch *batch, int kind)
{
    /* One for the picture and one for the mirror. */
    static struct { uint32_t revision; int kind; const VertexShader *shader; } last[2];
    const int which = kind & VERTEX_MIRRORED ? 1 : 0;
    uint32_t length;

    if (last[which].shader && last[which].revision == batch->program_revision && last[which].kind == kind)
        return last[which].shader;
    length = vertex_program_length(batch->program, batch->program_start);
    if (!length) {
        missing("a vertex program without an end");
        return NULL;
    }
    last[which].shader = known_vertex(batch->program, batch->program_start, length, kind);
    last[which].revision = batch->program_revision;
    last[which].kind = kind;
    return last[which].shader;
}

static uint64_t pixel_shader(const PixelState *state)
{
    static PixelState last;
    static uint64_t name;

    if (!name || memcmp(&last, state, sizeof last)) {
        last = *state;
        name = known_pixel(state);
    }
    return name;
}

/* A thing of the world whose shaders are new is left out for the few frames until they are made, where the whole game would
 * stop otherwise. Whatever lies on top or is drawn into a texture has to be there at once. */
static int can_be_late(const Surface *target, const VertexShader *vertex)
{
    return !vertex->on_screen && target->width == 640 && target->height == 480 && !target->swizzled;
}

/* The W buffer keeps the distance itself: with a near plane as close as this game's, z would be too coarse to
 * tell a shadow from the ground it lies on. */
static int has_w_buffer(const uint32_t *reg)
{
    return REG(SET_CONTROL0) >> 16 & 1;
}

/* Our depth is upside down: less becomes greater. */
static uint32_t upside_down(uint32_t compare)
{
    return (compare & ~5u) | (compare & 1) << 2 | (compare >> 2 & 1);
}

static void read_pipeline(PipelineState *state, const uint32_t *reg, int has_depth)
{
    uint32_t mask = REG(SET_COLOR_MASK);

    state->lines = REG(SET_FRONT_POLYGON_MODE) == 0x1B01;
    if (REG(SET_CULL_FACE_ENABLE)) {
        state->cull = REG(SET_CULL_FACE);
        state->front = REG(SET_FRONT_FACE);
    }
    state->samples = surfaces_samples();
    state->has_depth = has_depth != 0;
    if (has_depth) {
        state->depth_test = REG(SET_DEPTH_TEST_ENABLE) != 0;
        state->depth_write = state->depth_test && REG(SET_DEPTH_MASK);
        state->depth_func = state->depth_test ? upside_down(REG(SET_DEPTH_FUNC)) : 0;
        if (state->depth_test && REG(SET_CONTROL0) >> 12 & 1)
            missing("a depth buffer of floats");
        if (REG(SET_STENCIL_TEST_ENABLE)) {
            state->stencil_test = 1;
            state->stencil_func = REG(SET_STENCIL_FUNC);
            state->stencil_fail = REG(SET_STENCIL_OP_FAIL);
            state->stencil_zfail = REG(SET_STENCIL_OP_ZFAIL);
            state->stencil_zpass = REG(SET_STENCIL_OP_ZPASS);
            state->stencil_read = REG(SET_STENCIL_FUNC_MASK) & 0xFF;
            state->stencil_write = REG(SET_STENCIL_MASK) & 0xFF;
        }
    }
    state->depth_clamp = REG(SET_ZMIN_MAX_CONTROL) >> 4 & 1;
    if (REG(SET_POLY_OFFSET_FILL_ENABLE)) {
        state->biased = 1;
        state->bias_slope = -bits_to_float(REG(SET_POLYGON_OFFSET_SCALE_FACTOR));
        if (has_w_buffer(reg))
            missing("a depth offset in a W buffer");
    }
    if (REG(SET_BLEND_ENABLE)) {
        state->blend = 1;
        state->blend_source = REG(SET_BLEND_FUNC_SFACTOR);
        state->blend_target = REG(SET_BLEND_FUNC_DFACTOR);
        state->blend_equation = REG(SET_BLEND_EQUATION);
    }
    state->color_mask = (mask & 0x00010000 ? SDL_GPU_COLORCOMPONENT_R : 0u)
                      | (mask & 0x00000100 ? SDL_GPU_COLORCOMPONENT_G : 0u)
                      | (mask & 0x00000001 ? SDL_GPU_COLORCOMPONENT_B : 0u)
                      | (mask & 0x01000000 ? SDL_GPU_COLORCOMPONENT_A : 0u);
    if (REG(SET_LOGIC_OP_ENABLE))
        missing("a logic operation");
    if (REG(SET_TWO_SIDE_LIGHT_EN))
        missing("two-sided lighting");
    if (REG(SET_ZPASS_PIXEL_COUNT_ENABLE))
        missing("a visibility test");
}

/* The surface clip and the first window clip, in the game's pixels. */
static SDL_Rect clip_area(const uint32_t *reg, const Surface *surface)
{
    uint32_t horizontal = REG(SET_SURFACE_CLIP_HORIZONTAL);
    uint32_t vertical = REG(SET_SURFACE_CLIP_VERTICAL);
    SDL_Rect clip = {
        (int)(horizontal & 0xFFFF), (int)(vertical & 0xFFFF),
        (int)(horizontal >> 16), (int)(vertical >> 16)
    };
    const SDL_Rect whole = { 0, 0, (int)surface->width, (int)surface->height };

    if (REG(SET_WINDOW_CLIP_TYPE)) {
        missing("a window clip that draws outside");
    } else if (REG(SET_WINDOW_CLIP_HORIZONTAL) | REG(SET_WINDOW_CLIP_VERTICAL)) {
        uint32_t x = REG(SET_WINDOW_CLIP_HORIZONTAL), y = REG(SET_WINDOW_CLIP_VERTICAL);
        const SDL_Rect window = {
            (int)(x & 0xFFFF), (int)(y & 0xFFFF),
            (int)(x >> 16) - (int)(x & 0xFFFF) + 1, (int)(y >> 16) - (int)(y & 0xFFFF) + 1
        };

        for (int i = 1; i < 8; i++)
            if (REG(SET_WINDOW_CLIP_HORIZONTAL + 4 * i))
                missing("more than one window clip");
        if (!SDL_GetRectIntersection(&clip, &window, &clip))
            clip.w = clip.h = 0;
    }
    if (!SDL_GetRectIntersection(&clip, &whole, &clip))
        clip.w = clip.h = 0;
    return clip;
}

static void read_vertex_uniforms(VertexUniforms *out, const uint32_t *reg, const Surface *surface)
{
    int deep = (REG(SET_SURFACE_FORMAT) >> 4 & 0xF) != 1;

    memset(out, 0, sizeof *out);
    out->screen[0] = 2.0f / (float)surface->width;
    out->screen[1] = 2.0f / (float)surface->height;
    out->screen[2] = 1.0f / (deep ? 16777215.0f : 65535.0f);
    /* From the middle of the chip's pixel to that of the first smaller one. With several samples an edge there would
     * give half a pixel to each of two rectangles, and one of them reads its texture behind its end: between the
     * pixels it covers the same ones as a whole. */
    out->screen[3] = surfaces_samples() == SDL_GPU_SAMPLECOUNT_1 ? 0.5f / (float)surface_scale(surface) - 0.5f : -0.5f;
    if (REG(SET_FOG_ENABLE)) {
        out->fog[0] = bits_to_float(REG(SET_FOG_PARAMS));
        out->fog[1] = bits_to_float(REG(SET_FOG_PARAMS + 4));
        out->fog[2] = (float)(REG(SET_FOG_MODE) - 0x800u);
        out->fog[3] = 1.0f;
    }
    out->point[0] = (float)REG(SET_POINT_SIZE) / 8.0f;
    out->point[1] = (float)surface_scale(surface);
    out->point[2] = has_w_buffer(reg) ? 1.0f : 0.0f;
    out->point[3] = REG(SET_POLY_OFFSET_FILL_ENABLE) ? bits_to_float(REG(SET_POLYGON_OFFSET_BIAS)) : 0.0f;
}

static void read_pixel_uniforms(PixelUniforms *out, const uint32_t *reg)
{
    uint32_t fog = REG(SET_FOG_COLOR);

    for (int i = 0; i < 8; i++) {
        unpack_color(REG(SET_COMBINER_FACTOR0 + 4 * i), out->factor0[i]);
        unpack_color(REG(SET_COMBINER_FACTOR1 + 4 * i), out->factor1[i]);
    }
    unpack_color(REG(SET_SPECULAR_FOG_FACTOR), out->final0);
    unpack_color(REG(SET_SPECULAR_FOG_FACTOR + 4), out->final1);
    /* Red is in the low byte here. */
    unpack_color((fog & 0xFF00FF00u) | (fog & 0xFF) << 16 | (fog >> 16 & 0xFF), out->fog_color);
    out->alpha_ref[0] = (float)(REG(SET_ALPHA_REF) & 0xFF);
}

static SDL_GPUTexture *blank(void)
{
    static SDL_GPUTexture *texture;
    const SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = 1, .height = 1, .layer_count_or_depth = 1, .num_levels = 1
    };
    SDL_GPUTextureRegion region = { .w = 1, .h = 1, .d = 1 };

    if (!texture) {
        texture = SDL_CreateGPUTexture(device, &info);
        region.texture = texture;
        *(uint32_t *)commands_upload(&region, 4, 1) = 0xFFFFFFFFu;
    }
    return texture;
}

/* What a batch shows */
typedef struct {
    uint32_t width;             /* of the first texture, 0 without one or when the game drew it itself */
    SDL_GPUTexture *drawn[5];   /* those that another pass draws */
    uint32_t drawn_count;
    int holes;                  /* something in them is transparent */
} Sampled;

/* Asked for by the player. */
static int smooth_menus;

/* What lies flat goes over one texture, and says where it begins and ends on it. Most of it is drawn hard, as a texel was
 * a pixel. In a larger picture pixels lie on the very edge too. */
static void use_flat(const Nv2aRawBatch *batch, const uint32_t *reg, const Surface *target, PixelState *state, TextureUse *use)
{
    enum { COORDINATES = 3, HARD = 1 };
    const float near = 0.01f;
    float low, high;

    for (int axis = 0; axis < 2; axis++)
        use->once[axis] = vertices_span(batch, COORDINATES, axis, &low, &high) && low > -near && high < 1 + near;
    use->smooth = smooth_menus && surface_scale(target) > 1 && (REG(SET_TEXTURE_FILTER) >> 24 & 0xF) == HARD;
    if (use->smooth && !use->from_pack) {
        use->smooth = 0;
        state->texture[0].border |= SMOOTHED;
    }
}

static uint32_t read_textures(const Nv2aRawBatch *batch, const uint32_t *reg, const Surface *target, int flat, PixelState *state,
                              PixelUniforms *uniforms, SDL_GPUTextureSamplerBinding *bindings,
                              Sampled *sampled)
{
    uint32_t count = 0;

    for (int i = 0; i < 4; i++) {
        const uint32_t at = 0x40u * (uint32_t)i;
        SDL_GPUTexture *picture = NULL;
        Texture texture;
        Surface *surface;
        TextureLook look = { 0 };
        TextureUse use = { 0 };

        if (!pixel_stage_samples(state->stage_program, i))
            continue;
        texture_read(&texture, reg, i);
        uniforms->texture_scale[i][0] = uniforms->texture_scale[i][1] = 1.0f;
        surface = texture.cube || texture.depth > 1 ? NULL : surface_behind(&texture);
        if (surface) {
            surface_refresh(surface);
            surface->used = target->used;
            picture = surface == target ? surface_copy(surface)
                    : surface_scale(surface) > surface_scale(target) ? surface_average(surface) : surface_picture(surface);
            /* Only the shadows of figures are swizzled. */
            if (i == 1 && surface->swizzled && state->sun & SUN_SHINES)
                state->sun |= SUN_FIGURES;
            if (surface != target)
                sampled->drawn[sampled->drawn_count++] = picture;
            texture.width = surface->width;
            texture.height = surface->height;
        } else if (REG(SET_TEXTURE_CONTROL0 + at) & 0x40000000u) {
            picture = texture_picture(&texture, &look);
            if (!i)
                sampled->width = texture.width;
        }
        if (picture && texture_is_linear(texture.format)) {
            uniforms->texture_scale[i][0] = 1.0f / (float)texture.width;
            uniforms->texture_scale[i][1] = 1.0f / (float)texture.height;
        }
        state->texture[i].kind = !picture ? TEXTURE_PLAIN
                               : texture.cube ? TEXTURE_CUBE : texture.depth > 1 ? TEXTURE_VOLUME : TEXTURE_PLAIN;
        state->texture[i].alpha_kill = REG(SET_TEXTURE_CONTROL0 + at) >> 2 & 1;
        /* The shadows of figures come with alpha and without it, and nothing reads it: one shader does for both. */
        state->texture[i].opaque = texture_is_opaque(texture.format) && (state->texture[i].alpha_kill || pixel_state_reads_alpha(state, i));
        if (REG(SET_TEXTURE_FORMAT + at) & 8) {
            uint32_t address = REG(SET_TEXTURE_ADDRESS + at);

            state->texture[i].border = (uint8_t)(((address & 0xF) == 4 ? BORDER_U : 0)
                                                 | ((address >> 8 & 0xF) == 4 ? BORDER_V : 0)
                                                 | ((address >> 16 & 0xF) == 4 ? BORDER_W : 0));
            unpack_color(REG(SET_TEXTURE_BORDER_COLOR + at), uniforms->border_color[i]);
        }
        use.from_pack = look.from_pack;
        if (flat && !i && picture && !surface && state->texture[i].kind == TEXTURE_PLAIN)
            use_flat(batch, reg, target, state, &use);
        bindings[count].texture = picture ? picture : blank();
        bindings[count++].sampler = texture_sampler(reg, i, &use);
        sampled->holes |= picture && !look.solid && !texture_is_opaque(texture.format);
    }
    return count;
}

/* Leaves and grass are rectangles with holes in their texture, which anti-aliasing does not see:
 * their shader runs for every sample, unless blending already softens the edges of the holes.
 * Never for light that is only added, which has no edges. */
static uint32_t has_holes(const uint32_t *reg, const PixelState *state, const Sampled *sampled)
{
    enum { HARD_EDGE = 0x20, ONE = 1 };
    const uint32_t blends = REG(SET_BLEND_ENABLE), limit = REG(SET_ALPHA_REF) & 0xFF;

    return state->alpha_func && sampled->holes
           && (!blends || (limit >= HARD_EDGE && REG(SET_BLEND_FUNC_DFACTOR) != ONE));
}

static void begin_pass(const Targets *targets, const Surface *surface)
{
    passes_target(targets);
    if (passes_number() == bound.pass)
        return;
    pass_viewport((float)(surface->width * surface_scale(surface)), (float)(surface->height * surface_scale(surface)));
    pass_stencil(0);
    bound.pipeline = NULL;
    bound.scissor.w = -1;
    bound.blend_color.a = -1.0f;
    bound.stencil_ref = 0;
    /* A pass can be sent in another order and has to bring everything itself. */
    bound.constants_sent = bound.vertex_sent = bound.pixel_sent = bound.sun_vertex_sent = bound.sun_pixel_sent = bound.lamps_sent = 0;
    bound.pass = passes_number();
}

static void set_scissor(const Surface *surface, SDL_Rect area)
{
    int scale = (int)surface_scale(surface);

    area = (SDL_Rect){ area.x * scale, area.y * scale, area.w * scale, area.h * scale };
    if (!SDL_RectsEqual(&area, &bound.scissor))
        pass_scissor(area);
    bound.scissor = area;
}

static void set_blend_color(const uint32_t *reg)
{
    float parts[4];
    SDL_FColor color;

    unpack_color(REG(SET_BLEND_COLOR), parts);
    color = (SDL_FColor){ parts[0], parts[1], parts[2], parts[3] };
    if (REG(SET_BLEND_FUNC_SFACTOR) == 0x8003 || REG(SET_BLEND_FUNC_SFACTOR) == 0x8004
        || REG(SET_BLEND_FUNC_DFACTOR) == 0x8003 || REG(SET_BLEND_FUNC_DFACTOR) == 0x8004)
        color.r = color.g = color.b = color.a;
    if (memcmp(&color, &bound.blend_color, sizeof color))
        pass_blend_color(color);
    bound.blend_color = color;
}

static void send_uniforms(const Nv2aRawBatch *batch, const VertexUniforms *vertex,
                          const PixelUniforms *pixel)
{
    if (!bound.constants_sent
        || memcmp(bound.constants, batch->constants, sizeof bound.constants)) {
        memcpy(bound.constants, batch->constants, sizeof bound.constants);
        pass_vertex_data(0, bound.constants, sizeof bound.constants);
        bound.constants_sent = 1;
    }
    if (!bound.vertex_sent || memcmp(&bound.vertex, vertex, sizeof *vertex)) {
        bound.vertex = *vertex;
        pass_vertex_data(1, vertex, sizeof *vertex);
        bound.vertex_sent = 1;
    }
    if (!bound.pixel_sent || memcmp(&bound.pixel, pixel, sizeof *pixel)) {
        bound.pixel = *pixel;
        pass_pixel_data(0, pixel, sizeof *pixel);
        bound.pixel_sent = 1;
    }
}

static void send_sun_vertex(void)
{
    const SunVertex *vertex = sunlight_vertex();

    if (!bound.sun_vertex_sent || memcmp(&bound.sun_vertex, vertex, sizeof *vertex)) {
        bound.sun_vertex = *vertex;
        pass_vertex_data(2, vertex, sizeof *vertex);
        bound.sun_vertex_sent = 1;
    }
}

static void send_sun(uint32_t sun)
{
    send_sun_vertex();
    /* The same for all of a level in a frame. */
    if (bound.sun_slot != sunlight_slot())
        bound.sun_pixel_sent = bound.lamps_sent = 0;
    bound.sun_slot = sunlight_slot();
    if (sun & SUN_SHINES && !bound.sun_pixel_sent) {
        pass_pixel_data(1, sunlight_pixel(), sizeof(SunPixel));
        bound.sun_pixel_sent = 1;
    }
    if (sun & LAMPS_SHINE && !bound.lamps_sent) {
        pass_pixel_data(sun & SUN_SHINES ? 2 : 1, lamps_pixel(), sizeof(LampPixel));
        bound.lamps_sent = 1;
    }
}

/* Light that is only added has none of its own to take away. */
static const uint8_t (*piece_of(const Nv2aRawBatch *batch, const uint32_t *reg, const Surface *target))[4]
{
    enum { ONE = 1 };
    const bool counts = target->width == 640 && target->height == 480 && !(REG(SET_BLEND_ENABLE) && REG(SET_BLEND_FUNC_DFACTOR) == ONE);

    return counts ? sunlight_piece(batch) : NULL;
}

/* HT_LIGHT_ALONE=1 leaves out the textures of the land. */
static bool light_alone(void)
{
    static int alone = -1;

    if (alone < 0)
        alone = getenv("HT_LIGHT_ALONE") != NULL;
    return alone;
}

/* The world of this frame is done: the glow begins, and after it comes the display. */
static bool world_is_over;

static uint32_t program_name(const Nv2aRawBatch *batch)
{
    static uint32_t revision, name;
    static bool known;

    if (!known || revision != batch->program_revision)
        name = (uint32_t)hash_bytes(batch->program[batch->program_start], 16ull * vertex_program_length(batch->program, batch->program_start), 0);
    revision = batch->program_revision;
    known = true;
    return name;
}

/* The sky is a ball around the figure. By its middle it would be lit by whatever glows beside that. */
static bool is_vast(const Nv2aRawBatch *batch)
{
    const float farthest = 150;
    float low, high;

    for (int axis = 0; axis < 3; axis++)
        if (vertices_span(batch, 0, axis, &low, &high) && SDL_max(-low, high) > farthest)
            return true;
    return false;
}

/* The game has other programs while one of its lights shines on a batch, with two of them in the constants 14 to 19. A piece of the
 * level gets that light for each pixel instead, and figures more of it. What glows shines on figures and loose things too. */
static const Nv2aRawBatch *with_lamps(const Nv2aRawBatch *batch, const uint32_t *reg, const Surface *target, SDL_Rect clip, bool is_piece)
{
    enum { NONE, LOOSE, FIGURE, LAND_LIT = 0x464D8462, LOOSE_LIT = 0x483480FE, ONE = 1, ADDS = 0x8006 };
    static float constants[VERTEX_CONSTANTS][4];
    static Nv2aRawBatch changed;
    const uint32_t name = program_name(batch), blends = REG(SET_BLEND_ENABLE);
    const bool lit = name == LAND_LIT || name == LOOSE_LIT || name == 0x7E462041 || name == 0x75A29284;
    const int kind = name == 0x6F90C3EC || name == 0x18E2AC76 || name == 0x7E462041 || name == 0x75A29284 ? FIGURE
                   : name == 0x6C207AB0 || name == 0xCCCB4C72 || name == LAND_LIT || name == LOOSE_LIT ? LOOSE : NONE;
    const bool in_world = !world_is_over && target->width == 640 && target->height == 480 && clip.w == 640 && sunlight_sees();
    bool glows_on;

    /* The black around a dark crystal is a yellow disc that is taken away from the picture. */
    if (in_world && ((blends && REG(SET_BLEND_EQUATION) == ADDS) || name == 0x31C8C6BE) && !is_piece)
        glows_see(batch, reg, name, REG(SET_BLEND_FUNC_DFACTOR) == ONE);
    glows_on = in_world && !is_piece && kind != NONE && !(kind == LOOSE && (blends || is_vast(batch)));
    if (!lit && !glows_on)
        return batch;
    memcpy(constants, batch->constants, sizeof constants);
    for (int k = 0; lit && k < 3; k++) {
        constants[96 + 15][k] *= is_piece ? 0 : lamps_figures();
        constants[96 + 19][k] *= is_piece ? 0 : lamps_figures();
    }
    if (glows_on)
        lamps_shine_on(constants, kind == FIGURE);
    changed = *batch;
    changed.constants = (const float (*)[4])constants;
    return &changed;
}

/* HT_GPU_BATCHES=FILE lists what the frame after each screenshot draws. */
static FILE *batch_list;

static void list_batch(const Nv2aRawBatch *batch, const uint32_t *reg)
{
    uint32_t length = vertex_program_length(batch->program, batch->program_start);

    fprintf(batch_list, "draw target %08X zeta %08X format %08X program %08X depth %u%u func %X blend %u clip %08X %08X\n",
            REG(SET_SURFACE_COLOR_OFFSET), REG(SET_SURFACE_ZETA_OFFSET), REG(SET_SURFACE_FORMAT),
            (uint32_t)hash_bytes(batch->program[batch->program_start], 16ull * length, 0),
            REG(SET_DEPTH_TEST_ENABLE), REG(SET_DEPTH_MASK), REG(SET_DEPTH_FUNC),
            REG(SET_BLEND_ENABLE), REG(SET_SURFACE_CLIP_HORIZONTAL), REG(SET_SURFACE_CLIP_VERTICAL));
    fprintf(batch_list, "  alpha %u %X %02X blend %X %X %X %08X mask %08X stencil %u %X %02X %02X %X %X %X %02X\n",
            REG(SET_ALPHA_TEST_ENABLE), REG(SET_ALPHA_FUNC), REG(SET_ALPHA_REF), REG(SET_BLEND_FUNC_SFACTOR),
            REG(SET_BLEND_FUNC_DFACTOR), REG(SET_BLEND_EQUATION), REG(SET_BLEND_COLOR), REG(SET_COLOR_MASK),
            REG(SET_STENCIL_TEST_ENABLE), REG(SET_STENCIL_FUNC), REG(SET_STENCIL_FUNC_REF),
            REG(SET_STENCIL_FUNC_MASK), REG(SET_STENCIL_OP_FAIL), REG(SET_STENCIL_OP_ZFAIL),
            REG(SET_STENCIL_OP_ZPASS), REG(SET_STENCIL_MASK));
    fprintf(batch_list, "  stages %08X control0 %08X depth offset %u bias %g slope %g\n", REG(SET_SHADER_STAGE_PROGRAM), REG(SET_CONTROL0),
            REG(SET_POLY_OFFSET_FILL_ENABLE), bits_to_float(REG(SET_POLYGON_OFFSET_BIAS)),
            bits_to_float(REG(SET_POLYGON_OFFSET_SCALE_FACTOR)));
    for (int i = 0; i < 4; i++)
        if (pixel_stage_samples(REG(SET_SHADER_STAGE_PROGRAM), i)) {
            const uint8_t *data;
            Texture texture;

            texture_read(&texture, reg, i);
            /* The whole word: its dimensions and depth are not read anywhere else yet. */
            fprintf(batch_list, "  texture %d %08X %ux%u format %02X word %08X", i, texture.address,
                    texture.width, texture.height, texture.format, REG(SET_TEXTURE_FORMAT + 0x40u * (uint32_t)i));
            /* Zeros here are a texture that never arrived. */
            data = guest_memory(texture.address, 16);
            for (int k = 0; data && k < 16; k++)
                fprintf(batch_list, "%s%02X", k % 4 ? "" : " ", data[k]);
            fprintf(batch_list, "\n");
        }
    fprintf(batch_list, "  combiners %u: colour %08X %08X alpha %08X %08X, last %08X %08X, fog %u %08X\n",
            REG(SET_COMBINER_CONTROL) & 0xF, REG(SET_COMBINER_COLOR_ICW), REG(SET_COMBINER_COLOR_OCW),
            REG(SET_COMBINER_ALPHA_ICW), REG(SET_COMBINER_ALPHA_OCW), REG(SET_COMBINER_SPECULAR_FOG_CW0),
            REG(SET_COMBINER_SPECULAR_FOG_CW1), REG(SET_FOG_ENABLE), REG(SET_FOG_COLOR));
    vertices_list(batch_list, batch, vertex_program_inputs(batch->program, batch->program_start));
    /* Direct3D calls the 96th constant the first. Its own, such as the viewport, come before that. */
    for (int i = -96; i < 96; i++) {
        const float *c = batch->constants[96 + i];

        if (!c[0] && !c[1] && !c[2] && !c[3])
            continue;
        fprintf(batch_list, "  c%d %g %g %g %g\n", i, c[0], c[1], c[2], c[3]);
    }
}

/* How many draws were left out of this frame. */
static int lacks;

/* Grass comes once the land and the shadows of figures on it are there, and before smoke and light, which leave no depth. What it needs
 * is taken from the last batch of land. */
static struct {
    bool waits, done;
    float constants[VERTEX_CONSTANTS][4];
    VertexUniforms vertex;
    PixelUniforms pixel;
    Targets targets;
    const Surface *surface;
    SDL_Rect clip;
} meadow;

static void draw_meadow(void)
{
    if (!meadow.waits || meadow.done)
        return;
    meadow.done = true;
    begin_pass(&meadow.targets, meadow.surface);
    set_scissor(meadow.surface, meadow.clip);
    if (!grass_draw((const float (*)[4])meadow.constants, &meadow.vertex, &meadow.pixel, surfaces_samples()))
        return;
    bound.pipeline = NULL;
    bound.constants_sent = bound.vertex_sent = bound.pixel_sent = bound.sun_vertex_sent = bound.sun_pixel_sent = bound.lamps_sent = 0;
}

/* The figures once more, now as the sun sees them: each pixel keeps the nearest to it. */
static void draw_figures(const Nv2aRawBatch *land)
{
    enum { ONE = 1, SMALLER = 0x8007 };
    const int count = sunlight_figures(land);
    const PixelState seen = { .sun = SUN_SEES };
    const Targets targets = { .color = sunlight_figures_target(), .clear_color = 1, .color_value = { 1, 1, 1, 1 } };
    const VertexUniforms uniforms = { .screen = { 2.0f / SUN_FIGURES_SIDE, 2.0f / SUN_FIGURES_SIDE, 1.0f / 16777215.0f }, .point = { 1, 1 },
                                      .wide = { 1 } };

    if (!count || !targets.color)
        return;
    passes_target(&targets);
    pass_viewport(SUN_FIGURES_SIDE, SUN_FIGURES_SIDE);
    pass_scissor((SDL_Rect){ 0, 0, SUN_FIGURES_SIDE, SUN_FIGURES_SIDE });
    for (int i = 0; i < count; i++) {
        const SunFigure *figure = sunlight_figure_number(i);
        const uint32_t start = figure->batch.program_start, length = vertex_program_length(figure->batch.program, start);
        const VertexShader *vertex = length ? known_vertex(figure->batch.program, start, length, 0) : NULL;
        PipelineState state;
        VertexRange range;
        SDL_GPUGraphicsPipeline *pipeline;

        memset(&state, 0, sizeof state);
        state.depth_clamp = 1;
        state.blend = 1;
        state.blend_source = state.blend_target = ONE;
        state.blend_equation = SMALLER;
        state.color_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B | SDL_GPU_COLORCOMPONENT_A;
        if (!vertex || !vertices_write(&figure->batch, vertex->inputs, NULL, NULL, &state, &range)
            || !(pipeline = known_draw(vertex, known_pixel(&seen), &state, 0)))
            continue;
        pass_pipeline(pipeline, 0);
        pass_vertex_data(0, figure->constants, sizeof figure->constants);
        pass_vertex_data(1, &uniforms, sizeof uniforms);
        pass_draw_indexed(range.vertex_offset, range.index_offset, range.wide, range.index_count);
    }
}

static WaterKind water_of(const uint32_t *reg, const Surface *target)
{
    Texture texture;

    if (!water_on() || target->width != 640 || target->height != 480 || !pixel_stage_samples(REG(SET_SHADER_STAGE_PROGRAM), 0))
        return NO_WATER;
    texture_read(&texture, reg, 0);
    return water_kind(texture.address);
}

/* How far what lies level in a batch is from the camera, squared, and how high it is there: far out the sea can rise to the horizon. Less than
 * 0 when nothing in it does. */
static float nearest_water(const Nv2aRawBatch *batch, const uint8_t (*piece)[4], float *height)
{
    enum { CORNERS = 8192, UP = 248 /* of 255 */ };
    static float corners[CORNERS][4];
    const uint32_t count = vertices_numbers(batch, 0, corners, CORNERS);
    float low[3], high[3], nearest = 0, away = 0, eye[3];
    bool any = false;

    for (int k = 0; k < 3; k++)
        eye[k] = sunlight_vertex()->place[k][3];
    *height = 0;
    for (uint32_t i = 0; i < count; i++) {
        float at[3], off = 0;

        if (piece[i][1] < UP)
            continue;
        sunlight_world(corners[i], at);
        for (int k = 0; k < 3; k++) {
            low[k] = any ? SDL_min(low[k], at[k]) : at[k];
            high[k] = any ? SDL_max(high[k], at[k]) : at[k];
            off += (at[k] - eye[k]) * (at[k] - eye[k]);
        }
        if (!any || off < nearest) {
            nearest = off;
            *height = at[1];
        }
        any = true;
    }
    /* The corner can be far away though the camera is right above. */
    for (int k = 0; k < 3 && any; k++) {
        const float off = k == 1 ? eye[1] - *height : SDL_max(SDL_max(low[k] - eye[k], eye[k] - high[k]), 0.0f);

        away += off * off;
    }
    return any ? away : -1;
}

/* The game paints white rings around whoever swims, flat ones that lie on the water. Ours are waves, and those stay as a faint light on them. */
static const Nv2aRawBatch *with_faint_rings(const Nv2aRawBatch *batch, const uint32_t *reg)
{
    enum { ONE = 1, CORNERS = 8, SHOWN = 96 + 11 };
    static float constants[VERTEX_CONSTANTS][4];
    static Nv2aRawBatch changed;
    float corners[CORNERS][4], at[3];

    if (batch->count > CORNERS || !REG(SET_BLEND_ENABLE) || REG(SET_BLEND_FUNC_DFACTOR) != ONE || vertices_numbers(batch, 0, corners, CORNERS) != 4
        || corners[0][1] != corners[1][1] || corners[0][1] != corners[2][1] || corners[0][1] != corners[3][1] || !sunlight_world_of(batch, corners[0], at)
        || !water_is_at(at[1]))
        return batch;
    memcpy(constants, batch->constants, sizeof constants);
    constants[SHOWN][3] *= 0.35f;
    changed = *batch;
    changed.constants = (const float (*)[4])constants;
    return &changed;
}

static void send_water(void)
{
    uint32_t size;
    const void *data = water_pixel(&size);

    send_sun_vertex();
    pass_pixel_data(1, data, size);
    bound.sun_pixel_sent = bound.lamps_sent = 0;
}

/* The same draw as the water shows it, NULL while its shaders are being made. */
static SDL_GPUGraphicsPipeline *mirrored(const Nv2aRawBatch *batch, const uint32_t *reg, bool sky, uint32_t alpha_func, int kind, const PixelState *look, const PipelineState *given)
{
    const VertexShader *vertex = vertex_shader(batch, kind | VERTEX_MIRRORED);
    PixelState pixel = *look;
    PipelineState state = *given;

    /* As few kinds of shaders as will do (shader_list.c). */
    pixel.every_sample = 0;
    pixel.sun &= ~(uint32_t)(MIRRORS | SUN_FIGURES);
    pixel.alpha_func = alpha_func;
    state.cull = state.front = 0;
    state.depth_write &= !state.blend;
    state.depth_func = state.depth_test ? REG(SET_DEPTH_FUNC) : 0;
    /* Its alpha says where there is land and not only sky. */
    state.color_mask = state.blend || sky ? state.color_mask & ~(uint32_t)SDL_GPU_COLORCOMPONENT_A : state.color_mask | SDL_GPU_COLORCOMPONENT_A;
    return vertex ? known_draw(vertex, known_pixel(&pixel), &state, 0) : NULL;
}

static void draw(const Nv2aRawBatch *sent)
{
    const uint32_t *reg = nv2a_registers();
    PipelineState state;
    PixelState pixel_state;
    PixelUniforms pixel_uniforms;
    VertexUniforms vertex_uniforms;
    SDL_GPUTextureSamplerBinding textures[4 + SUN_PICTURES + GROUND_PICTURES + SHINE_PICTURES];
    SDL_GPUGraphicsPipeline *pipeline, *in_mirror = NULL;
    WaterKind water;
    int kind;
    const VertexShader *vertex;
    VertexRange range;
    Surface *color, *depth;
    SDL_Rect clip;
    Targets targets = { 0 };
    uint32_t texture_count, alpha_func;
    Sampled sampled = { 0 };
    WideChange change;
    const uint8_t (*piece)[4];
    const BounceCorner *paint;
    const Nv2aRawBatch *batch = sent;
    bool is_land, no_fog, is_water, is_sky, mirrors;

    if ((REG(SET_TRANSFORM_EXECUTION_MODE) & 3) != 2) {
        missing("the fixed vertex pipeline");
        return;
    }
    if (batch_list)
        list_batch(batch, reg);
    color = surface_color(reg);
    if (!color) {
        missing("a draw without a colour surface");
        return;
    }
    depth = surface_depth(reg);
    clip = clip_area(reg, color);
    if (!clip.w || !clip.h)
        return;
    piece = piece_of(batch, reg, color);
    is_sky = water_on() && !piece && !REG(SET_BLEND_ENABLE) && is_vast(batch);
    water = water_of(reg, color);
    /* The foam that the game lays over the sea. Where the same picture falls down a wall it stays. */
    if (water == WATER_FOAM && piece) {
        float height;

        if (nearest_water(batch, piece, &height) >= 0 && water_is_at(height))
            return;
    }
    is_water = piece && water == WATER_SEA;
    mirrors = piece && (water == WATER_SWAMP || water == WATER_POOL || water == WATER_BROOK || water == WATER_ICE);
    is_land = piece && grass_on() && depth && clip.w == 640 && sunlight_is_land();
    if ((REG(SET_BLEND_ENABLE) && !piece) || !depth || color->width != 640)
        draw_meadow();

    memset(&state, 0, sizeof state);
    memset(&pixel_uniforms, 0, sizeof pixel_uniforms);
    pixel_state_read(&pixel_state, reg);
    /* A passage below ground has no sun, though the level beside it has one. */
    if (!sunlight_shines() && !lamps_on() && !is_water && !mirrors)
        piece = NULL;
    paint = piece && lamps_on() && !is_water ? sunlight_paint() : NULL;
    pixel_state.sun = piece ? (sunlight_shines() ? SUN_SHINES : 0) | (lamps_on() ? LAMPS_SHINE : 0) : 0;
    if (pixel_state.sun && light_alone())
        pixel_state.sun |= LIGHT_ALONE;
    if (mirrors) {
        float height;
        const float away = nearest_water(batch, piece, &height);

        if (away >= 0)
            water_level_at(height, away);
        pixel_state.sun |= MIRRORS;
        if (pixel_state.sun & SUN_SHINES && pixel_stage_samples(pixel_state.stage_program, 1))
            pixel_state.sun |= SUN_FIGURES;
    }
    if (is_water) {
        memset(&pixel_state, 0, sizeof pixel_state);
        pixel_state.stage_program = 1;
        pixel_state.sun = IS_WATER;
    }
    world_is_over |= color->width < 640 && !color->swizzled;
    if (lamps_on())
        batch = with_lamps(sent, reg, color, clip, piece != NULL);
    kind = (pixel_state.flat ? VERTEX_FLAT : 0) | (pixel_state.sun ? VERTEX_SUNLIT : 0) | (paint ? VERTEX_PAINTED : 0);
    vertex = vertex_shader(batch, kind);
    if (!vertex)
        return;
    if (water_on() && !piece && !vertex->on_screen)
        batch = with_faint_rings(batch, reg);
    no_fog = !is_water && !vertex->on_screen && depth && pixel_state_with_fog(&pixel_state);
    /* Only the shadows of figures are drawn into a swizzled one. */
    if (color->swizzled && !vertex->on_screen)
        sunlight_figure(batch);
    surface_refresh(color);
    texture_count = read_textures(batch, reg, color, vertex->on_screen, &pixel_state, &pixel_uniforms, textures, &sampled);
    if (pixel_state.sun & SUN_SHINES) {
        if (pixel_state.sun & SUN_FIGURES)
            draw_figures(batch);
        if (sunlight_figures_wait() && !mirrors)
            pixel_state.sun &= ~(uint32_t)SUN_FIGURES;
        sunlight_pictures(textures + texture_count);
        /* What comes before the figures in a frame does not look for them. Said all the same, it would cut the pass of the world in two. */
        if (sunlight_pixel()->figures[0] > 0)
            sampled.drawn[sampled.drawn_count++] = textures[texture_count + 1].texture;
        texture_count += SUN_PICTURES;
    }
    if (pixel_state.sun & LAMPS_SHINE) {
        sunlight_ground(textures + texture_count);
        texture_count += GROUND_PICTURES;
    }
    if (is_water) {
        water_pictures(textures + texture_count);
        texture_count += WATER_PICTURES - 1;
    }
    if (mirrors) {
        water_shine_pictures(textures + texture_count);
        texture_count += SHINE_PICTURES;
    }
    /* A card may leave out what lies behind only where no pixel can be dropped, and the sun is dear for what nobody sees. */
    alpha_func = pixel_state.alpha_func;
    if (pixel_state.sun && !mirrors && !sampled.holes && !REG(SET_BLEND_ENABLE) && sunlight_is_full(batch))
        pixel_state.alpha_func = 0;
    pixel_state.every_sample = has_holes(reg, &pixel_state, &sampled);
    read_vertex_uniforms(&vertex_uniforms, reg, color);
    if (no_fog)
        vertex_uniforms.fog[3] = 0;
    change = wide_change(batch, color, vertex->on_screen, sampled.width, &clip);
    vertex_uniforms.wide[0] = change.scale;
    vertex_uniforms.wide[1] = change.offset;
    read_pixel_uniforms(&pixel_uniforms, reg);
    read_pipeline(&state, reg, depth != NULL);
    /* After the textures: they can flush, and the vertices have to stay in the
     * buffers that are bound. */
    if (!vertices_write(batch, vertex->inputs, piece, paint, &state, &range))
        return;
    pipeline = known_draw(vertex, pixel_shader(&pixel_state), &state, !can_be_late(color, vertex));
    if (!pipeline) {
        lacks++;
        return;
    }
    if (water_mirrors(is_sky) && !is_water && depth && !world_is_over && clip.w == 640 && can_be_late(color, vertex))
        in_mirror = pipeline == bound.pipeline && bound.mirrored ? bound.mirrored : mirrored(batch, reg, is_sky, alpha_func, kind, &pixel_state, &state);
    targets.color = surface_target(color, 1);
    targets.depth = depth ? surface_target(depth, 1) : NULL;
    if (is_water) {
        float height;
        const float away = nearest_water(batch, piece, &height);

        water_batch(height, SDL_max(away, 0.0f), REG(SET_BLEND_ENABLE) != 0, sent->constants, &vertex_uniforms, pixel_uniforms.fog_color, color->width * surface_scale(color), color->height * surface_scale(color));
    }

    if (mirrors)
        water_shine(water, REG(SET_BLEND_ENABLE) != 0, color->width * surface_scale(color), color->height * surface_scale(color), pixel_uniforms.fog_color);
    begin_pass(&targets, color);
    if (is_water || mirrors)
        passes_show_mirror();
    for (uint32_t i = 0; i < sampled.drawn_count; i++)
        passes_reads(sampled.drawn[i]);
    set_scissor(color, clip);
    if (pipeline != bound.pipeline || in_mirror != bound.mirrored)
        pass_pipeline_mirrored(pipeline, state.depth_test || state.stencil_test, in_mirror, is_sky);
    bound.pipeline = pipeline;
    bound.mirrored = in_mirror;
    if (state.blend)
        set_blend_color(reg);
    if (state.stencil_test && bound.stencil_ref != (uint8_t)REG(SET_STENCIL_FUNC_REF)) {
        bound.stencil_ref = (uint8_t)REG(SET_STENCIL_FUNC_REF);
        pass_stencil(bound.stencil_ref);
    }
    send_uniforms(batch, &vertex_uniforms, &pixel_uniforms);
    if (is_water)
        send_water();
    else if (pixel_state.sun)
        send_sun(pixel_state.sun);
    if (mirrors) {
        uint32_t size;
        const void *data = water_shine_pixel(&size);

        pass_pixel_data(SHINE_DATA, data, size);
    }
    if (texture_count)
        pass_textures(textures, texture_count);
    pass_draw_indexed(range.vertex_offset, range.index_offset, range.wide, range.index_count);
    if (is_land && !REG(SET_BLEND_ENABLE) && has_w_buffer(reg)) {
        meadow.waits = true;
        memcpy(meadow.constants, sent->constants, sizeof meadow.constants);
        meadow.vertex = vertex_uniforms;
        meadow.pixel = pixel_uniforms;
        meadow.targets = targets;
        meadow.surface = color;
        meadow.clip = clip;
    }
    color->drawn = 1;
    if (depth) {
        const DepthKind kind = has_w_buffer(reg) ? DEPTH_W : DEPTH_Z;

        depth->drawn = 1;
        if (state.depth_test && depth->holds != DEPTH_NOTHING && depth->holds != kind)
            missing("z and w in the same depth buffer");
        if (state.depth_write)
            depth->holds = kind;
    }
}

/* What the vertex shaders make of the farthest is 0, and a clear to it lets everything through. */
static float cleared_depth(uint32_t value, uint32_t farthest, int w_buffer)
{
    if (value == farthest)
        return 0.0f;
    return w_buffer ? 1.0f / (float)SDL_max(value, 1u) : 1.0f - (float)value / (float)farthest;
}

enum { CLEAR_DEPTH = 1, CLEAR_STENCIL = 2 };

static void draw_batch(const Nv2aRawBatch *batch)
{
    const uint64_t start = timing_start();

    draw(batch);
    timing_end(TIME_DRAWING, start);
}

/* A part of the surface is cleared with a triangle inside the scissor. */
static void clear_part(const Targets *targets, const Surface *surface, SDL_Rect area,
                       uint32_t color_mask)
{
    static SDL_GPUShader *vertex, *pixel;
    Targets keep = { .color = targets->color, .depth = targets->depth };
    const float depth[4] = { targets->depth_value };
    PipelineState state;

    if (!vertex) {
        vertex = shader_compile(device, SDL_GPU_SHADERSTAGE_VERTEX,
            "#version 450\n"
            "layout(std140, set = 1, binding = 0) uniform Clear { vec4 depth; };\n"
            "void main() {\n"
            "    gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0,\n"
            "                       gl_VertexIndex == 2 ? 3.0 : -1.0, depth.x, 1.0);\n"
            "}\n", 0, 1);
        pixel = shader_compile(device, SDL_GPU_SHADERSTAGE_FRAGMENT,
            "#version 450\n"
            "layout(std140, set = 3, binding = 0) uniform Clear { vec4 color; };\n"
            "layout(location = 0) out vec4 result;\n"
            "void main() { result = color; }\n", 0, 1);
    }
    if (!vertex || !pixel)
        return;
    memset(&state, 0, sizeof state);
    state.vertex = vertex;
    state.pixel = pixel;
    state.primitive = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    state.has_depth = targets->depth != NULL;
    state.depth_test = state.depth_write = (uint32_t)targets->clear_depth;
    state.color_mask = color_mask;
    state.samples = surfaces_samples();
    state.stencil_test = (uint32_t)targets->clear_stencil;
    if (targets->clear_stencil) {
        state.stencil_fail = state.stencil_zfail = state.stencil_zpass = 0x1E01;
        state.stencil_read = state.stencil_write = 0xFF;
    }
    begin_pass(&keep, surface);
    set_scissor(surface, area);
    pass_pipeline(known_pipeline(&state), targets->clear_depth || targets->clear_stencil);
    pass_stencil(targets->stencil_value);
    pass_vertex_data(0, depth, sizeof depth);
    pass_pixel_data(0, targets->color_value, sizeof targets->color_value);
    pass_draw(3);
    bound.pipeline = NULL;
    bound.stencil_ref = targets->stencil_value;
    bound.constants_sent = bound.pixel_sent = 0;
}

/* The clear value has the format of the surface: FFFF is white in 16 bits. */
static void unpack_clear(uint32_t format, uint32_t value, float out[4])
{
    switch (format & 0xF) {
    case 1: case 2:
        out[0] = (float)(value >> 10 & 31) / 31.0f;
        out[1] = (float)(value >> 5 & 31) / 31.0f;
        out[2] = (float)(value & 31) / 31.0f;
        out[3] = (float)(value >> 15 & 1);
        break;
    case 3:
        out[0] = (float)(value >> 11 & 31) / 31.0f;
        out[1] = (float)(value >> 5 & 63) / 63.0f;
        out[2] = (float)(value & 31) / 31.0f;
        out[3] = 1.0f;
        break;
    default:
        unpack_color(value, out);
        break;
    }
}

static void clear(uint32_t flags)
{
    const uint32_t *reg = nv2a_registers();
    uint32_t x = REG(SET_CLEAR_RECT_HORIZONTAL), y = REG(SET_CLEAR_RECT_VERTICAL);
    uint32_t value = REG(SET_ZSTENCIL_CLEAR_VALUE);
    int deep = (REG(SET_SURFACE_FORMAT) >> 4 & 0xF) != 1;
    Surface *color = surface_color(reg), *depth = surface_depth(reg);
    Targets targets = { 0 };
    uint32_t color_mask = (flags & 0x10 ? SDL_GPU_COLORCOMPONENT_R : 0u)
                        | (flags & 0x20 ? SDL_GPU_COLORCOMPONENT_G : 0u)
                        | (flags & 0x40 ? SDL_GPU_COLORCOMPONENT_B : 0u)
                        | (flags & 0x80 ? SDL_GPU_COLORCOMPONENT_A : 0u);
    int whole;
    SDL_Rect area, rect = {
        (int)(x & 0xFFFF), (int)(y & 0xFFFF),
        (int)(x >> 16) - (int)(x & 0xFFFF) + 1, (int)(y >> 16) - (int)(y & 0xFFFF) + 1
    };

    if (batch_list)
        fprintf(batch_list, "clear target %08X depth %08X format %08X flags %02X colour %08X depth value %08X "
                            "area %d %d %d %d\n",
                REG(SET_SURFACE_COLOR_OFFSET), REG(SET_SURFACE_ZETA_OFFSET), REG(SET_SURFACE_FORMAT), flags,
                REG(SET_COLOR_CLEAR_VALUE), value, rect.x, rect.y, rect.w, rect.h);
    if (!color)
        return;
    area = (SDL_Rect){ 0, 0, (int)color->width, (int)color->height };
    if (!SDL_GetRectIntersection(&area, &rect, &area))
        return;
    surface_refresh(color);
    targets.clear_color = color_mask != 0;
    targets.clear_depth = depth && flags & CLEAR_DEPTH;
    targets.clear_stencil = depth && deep && flags & CLEAR_STENCIL;
    unpack_clear(REG(SET_SURFACE_FORMAT), REG(SET_COLOR_CLEAR_VALUE), targets.color_value);
    targets.depth_value = deep ? cleared_depth(value >> 8, 0xFFFFFF, has_w_buffer(reg))
                               : cleared_depth(value & 0xFFFF, 0xFFFF, has_w_buffer(reg));
    targets.stencil_value = (uint8_t)value;
    if (!targets.clear_color && !targets.clear_depth && !targets.clear_stencil)
        return;

    whole = area.w == (int)color->width && area.h == (int)color->height
            && (!color_mask || color_mask == 0xF);
    targets.color = surface_target(color, !whole || !color_mask);
    targets.depth = depth ? surface_target(depth, 1) : NULL;
    if (whole)
        begin_pass(&targets, color);
    else
        clear_part(&targets, color, area, color_mask);
    color->drawn |= targets.clear_color;
    if (depth)
        depth->drawn = 1;
    if (targets.clear_depth && whole)
        depth->holds = DEPTH_NOTHING;
}

static SDL_GPUBlitRegion region_of(const Surface *surface, SDL_GPUTexture *picture,
                                   uint32_t address, const Nv2aCopy *copy)
{
    uint32_t scale = surface_scale(surface), from = address - surface->address;

    return (SDL_GPUBlitRegion){
        .texture = picture,
        .x = from % surface->pitch / surface->bytes * scale, .y = from / surface->pitch * scale,
        .w = copy->width * scale, .h = copy->height * scale
    };
}

/* What was drawn on the card goes back to the game's memory. */
static void read_back(Surface *source, const Nv2aCopy *copy)
{
    extern ptrdiff_t g_xbox_mem_offset;
    uint32_t from = copy->source - source->address;
    uint32_t x = from % source->pitch / source->bytes, y = from / source->pitch;
    uint32_t *pixels = surface_read(source, 1);

    for (uint32_t row = 0; pixels && row < copy->height && y + row < source->height; row++) {
        const uint32_t *in = pixels + (y + row) * source->width + x;
        uint8_t *out = (uint8_t *)((uintptr_t)copy->target + g_xbox_mem_offset)
                       + (size_t)row * copy->target_pitch;

        for (uint32_t i = 0; i < copy->width && x + i < source->width; i++) {
            uint32_t p = in[i];

            if (copy->bytes_per_pixel == 4)
                ((uint32_t *)out)[i] = p;
            else
                ((uint16_t *)out)[i] = (uint16_t)((p >> 8 & 0xF800) | (p >> 5 & 0x07E0)
                                                  | (p >> 3 & 0x001F));
        }
    }
    free(pixels);
}

static int copy_pixels(const Nv2aCopy *copy)
{
    Surface *source = surface_at(copy->source, 0, 0), *target = surface_at(copy->target, 0, 0);

    if (!source || !source->drawn || source->bytes != copy->bytes_per_pixel)
        return 0;
    surface_refresh(source);
    if (target && target != source && target->bytes == source->bytes
        && target->pitch == copy->target_pitch) {
        SDL_GPUBlitInfo info = { .load_op = SDL_GPU_LOADOP_LOAD };

        surface_refresh(target);
        info.source = region_of(source, surface_picture(source), copy->source, copy);
        info.destination = region_of(target, surface_picture_to_change(target), copy->target, copy);
        SDL_BlitGPUTexture(commands_buffer(), &info);
        target->drawn = 1;
        return 1;
    }
    read_back(source, copy);
    return 1;
}

static void copied(const Nv2aCopy *copy)
{
    Surface *target = surface_at(copy->target, 0, 0);
    uint32_t from;

    if (!target || target->pitch != copy->target_pitch || target->bytes != copy->bytes_per_pixel)
        return;
    from = copy->target - target->address;
    surface_written(target, from % target->pitch / target->bytes, from / target->pitch,
                    copy->width, copy->height);
}

enum { FRAMES = 3 };

static struct {
    SDL_Mutex *lock;
    GpuFrame frame[FRAMES];
    int newest, shown;          /* -1: none */
    int unseen;
    void (*on_frame)(void);
} output = { .newest = -1, .shown = -1 };

static char screenshot_path[1200], shots_folder[1200];
static uint32_t screenshot_times = 1;
static SDL_AtomicInt screenshot_waits;

static void write_bmp(const char *path, const uint32_t *pixels, uint32_t width, uint32_t height)
{
    SDL_Surface *image = SDL_CreateSurfaceFrom((int)width, (int)height, SDL_PIXELFORMAT_XRGB8888,
                                               (void *)pixels, (int)width * 4);
    SDL_Surface *plain = SDL_ConvertSurface(image, SDL_PIXELFORMAT_BGR24);

    if (!plain || !SDL_SaveBMP(plain, path))
        fprintf(stderr, "[GPU] cannot write %s: %s\n", path, SDL_GetError());
    SDL_DestroySurface(plain);
    SDL_DestroySurface(image);
}

/* In the game's size, so that runs can be compared, or with HT_GPU_FULL_SHOTS=1
 * as it was drawn. */
static void save_surface(Surface *surface, const char *path)
{
    const uint32_t times = getenv("HT_GPU_FULL_SHOTS") ? surface_scale(surface) : screenshot_times;
    uint32_t *pixels = surface_read(surface, times);

    if (pixels)
        write_bmp(path, pixels, surface->width * times, surface->height * times);
    free(pixels);
}

/* HT_GPU_SURFACES=DIR keeps the latest picture of everything the game draws
 * into, taken together with each screenshot. */
static void save_all_surfaces(void)
{
    const char *folder = getenv("HT_GPU_SURFACES");
    char path[1200];

    for (int i = 0; folder && i < surfaces_count(); i++) {
        Surface *surface = surface_number(i);

        if (!surface)
            continue;
        snprintf(path, sizeof path, "%s/surface-%08X.bmp", folder, surface->address);
        save_surface(surface, path);
    }
}

/* HT_GPU_FRAMES=60:120 saves 120 frames in a row from second 60 on, beside the screenshots. Several of them
 * with commas between. Flicker shows only between neighbours. */
static void save_every_frame(Surface *surface)
{
    static const char *next;
    static unsigned from, left, number;
    static int started, more;
    char path[sizeof shots_folder + 32];

    if (!started) {
        started = 1;
        next = getenv("HT_GPU_FRAMES");
        more = next && SDL_sscanf(next, "%u:%u", &from, &left) == 2;
    }
    if (!more || !shots_folder[0] || SDL_GetTicks() < from * 1000ull)
        return;
    snprintf(path, sizeof path, "%s/frame-%03u-%04u.bmp", shots_folder, from, number++);
    save_surface(surface, path);
    if (--left) {
        /* The list is that of the next frame. */
        if (getenv("HT_GPU_BATCHES")) {
            if (batch_list)
                fclose(batch_list);
            snprintf(path, sizeof path, "%s/frame-%03u-%04u.txt", shots_folder, from, number);
            batch_list = fopen(path, "w");
        }
        return;
    }
    next = strchr(next, ',');
    more = next && SDL_sscanf(++next, "%u:%u", &from, &left) == 2;
    number = 0;
}

static struct { FILE *file; uint32_t seen; int count; } film;

static void film_frame(Surface *surface)
{
    static uint8_t row[3 * GPU_FILM_W];
    uint32_t *pixels;

    if (!film.file || surface->width != GPU_FILM_W || surface->height != GPU_FILM_H || film.seen++ % 2 || !(pixels = surface_read(surface, 1)))
        return;
    SDL_LockMutex(output.lock);
    for (int y = 0; film.file && y < GPU_FILM_H; y++) {
        for (int x = 0; x < GPU_FILM_W; x++)
            for (int k = 0; k < 3; k++)
                row[3 * x + k] = (uint8_t)(pixels[y * GPU_FILM_W + x] >> (16 - 8 * k));
        fwrite(row, sizeof row, 1, film.file);
    }
    film.count += film.file != NULL;
    SDL_UnlockMutex(output.lock);
    free(pixels);
}

void gpu_film(const char *path)
{
    SDL_LockMutex(output.lock);
    film.file = fopen(path, "wb");
    film.seen = 0;
    film.count = 0;
    SDL_UnlockMutex(output.lock);
}

int gpu_film_ends(void)
{
    int count;

    SDL_LockMutex(output.lock);
    if (film.file && fclose(film.file))
        film.count = 0;
    film.file = NULL;
    count = film.count;
    SDL_UnlockMutex(output.lock);
    return count;
}

void gpu_screenshot(const char *path)
{
    SDL_LockMutex(output.lock);
    SDL_strlcpy(shots_folder, path, sizeof shots_folder);
    *SDL_max(SDL_max(strrchr(shots_folder, '/'), strrchr(shots_folder, '\\')), shots_folder) = 0;
    SDL_strlcpy(screenshot_path, path, sizeof screenshot_path);
    SDL_SetAtomicInt(&screenshot_waits, 1);
    SDL_UnlockMutex(output.lock);
}

void gpu_screenshot_larger(const char *path, int times)
{
    screenshot_times = (uint32_t)times;
    gpu_screenshot(path);
}

bool gpu_screenshot_waits(void)
{
    return SDL_GetAtomicInt(&screenshot_waits) != 0;
}

void gpu_on_frame(void (*function)(void))
{
    output.on_frame = function;
}

int gpu_take_frame(GpuFrame *frame)
{
    int taken;

    SDL_LockMutex(output.lock);
    taken = output.unseen;
    if (output.newest >= 0) {
        output.shown = output.newest;
        *frame = output.frame[output.shown];
    }
    output.unseen = 0;
    SDL_UnlockMutex(output.lock);
    return taken;
}

static uint32_t halvings(uint32_t size)
{
    uint32_t count = 0;

    while (size >>= 1)
        count++;
    return count;
}

static void publish(Surface *surface)
{
    const uint32_t width = surface->width * surface_scale(surface);
    const uint32_t height = surface->height * surface_scale(surface);
    const SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
        .width = width, .height = height, .layer_count_or_depth = 1,
        .num_levels = 1 + halvings(surface_scale(surface))
    };
    const SDL_GPUTextureLocation source = { .texture = surface_picture(surface) };
    SDL_GPUTextureLocation target = { 0 };
    SDL_GPUCopyPass *pass;
    GpuFrame *frame;
    int next = 0;

    SDL_LockMutex(output.lock);
    while (next == output.newest || next == output.shown)
        next++;
    SDL_UnlockMutex(output.lock);
    frame = &output.frame[next];
    if (!frame->texture || frame->width != width || frame->height != height) {
        if (frame->texture)
            commands_release(frame->texture);
        *frame = (GpuFrame){ SDL_CreateGPUTexture(device, &info), width, height, info.num_levels };
    }
    target.texture = frame->texture;
    commands_frame_ends();
    pass = SDL_BeginGPUCopyPass(commands_buffer());
    SDL_CopyGPUTextureToTexture(pass, &source, &target, width, height, 1, false);
    SDL_EndGPUCopyPass(pass);
    if (frame->levels > 1)
        SDL_GenerateMipmapsForGPUTexture(commands_buffer(), frame->texture);
    commands_flush();

    SDL_LockMutex(output.lock);
    output.newest = next;
    output.unseen = 1;
    SDL_UnlockMutex(output.lock);
    if (output.on_frame)
        output.on_frame();
}

static struct {
    SDL_Mutex *lock;
    GpuPicture wanted;
} picture = { .wanted = { .scale = 1, .samples = 1, .anisotropy = 1, .squeeze = 1 } };

void gpu_set_picture(const GpuPicture *wanted)
{
    SDL_LockMutex(picture.lock);
    picture.wanted = *wanted;
    SDL_UnlockMutex(picture.lock);
}

static SDL_AtomicInt frames_drawn, drawn_scale, drawn_samples;

uint32_t gpu_frames(void)
{
    return (uint32_t)SDL_GetAtomicInt(&frames_drawn);
}

int gpu_draws_as(int scale, int samples)
{
    return SDL_GetAtomicInt(&drawn_scale) == scale && SDL_GetAtomicInt(&drawn_samples) == (int)surfaces_supported((uint32_t)samples);
}

uint32_t gpu_waited(void)
{
    return commands_waited();
}

uint32_t gpu_shaders_left(uint32_t *all)
{
    return device ? known_left(all) : (*all = 0);
}

int gpu_picture_scale(void)
{
    int scale;

    SDL_LockMutex(picture.lock);
    scale = picture.wanted.scale;
    SDL_UnlockMutex(picture.lock);
    return SDL_max(scale, 1);
}

static void change_picture(void)
{
    static int sun = -1, light = -1, water = -1;
    GpuPicture wanted;
    SDL_GPUSampleCount samples;

    SDL_LockMutex(picture.lock);
    wanted = picture.wanted;
    SDL_UnlockMutex(picture.lock);
    /* Another number of samples needs all pipelines anew. Until they are there it goes on with the old one. */
    samples = surfaces_supported((uint32_t)wanted.samples);
    if (samples != surfaces_samples() && !known_ready(samples))
        samples = surfaces_samples();
    surfaces_change((uint32_t)wanted.scale, 1u << samples);
    SDL_SetAtomicInt(&drawn_scale, wanted.scale);
    SDL_SetAtomicInt(&drawn_samples, (int)samples);
    wide_set_squeeze(wanted.squeeze);
    textures_set_anisotropy((uint32_t)wanted.anisotropy);
    textures_set_repair(wanted.repair_textures);
    smooth_menus = wanted.smooth_menus;
    sunlight_set(wanted.sun, wanted.light);
    lamps_strength(wanted.light);
    grass_set(wanted.grass, samples);
    water_set(wanted.water);
    if (sun != wanted.sun || light != wanted.light || water != wanted.water) {
        sun = wanted.sun;
        light = wanted.light;
        water = wanted.water;
        shader_list_learn(sun, light, water);
        known_more(false);
    }
    texture_packs_set(wanted.texture_packs, wanted.write_textures);
}

/* A frame without its sky would be a flash, so the last picture stays until everything is there. Not for long: in a new
 * place one thing after another is new. */
static int waits_for_rest(void)
{
    enum { LONGEST = 100 };
    static Uint64 since;
    const Uint64 now = SDL_GetTicks();

    if (!lacks)
        since = 0;
    else if (!since)
        since = now;
    lacks = 0;
    return since && now - since < LONGEST;
}

static void present(uint32_t address, uint32_t pitch)
{
    const uint32_t *reg = nv2a_registers();
    uint32_t vertical = REG(SET_SURFACE_CLIP_VERTICAL);
    Surface *surface = surface_at(address, pitch, (vertical & 0xFFFF) + (vertical >> 16));
    char path[sizeof screenshot_path];
    uint64_t start = timing_start();
    const int left_out = lacks, waits = waits_for_rest();

    if (left_out)
        timing_left_out(left_out, waits);
    if (batch_list) {
        fclose(batch_list);
        batch_list = NULL;
    }
    if (surface && waits) {
        commands_frame_ends();
        commands_flush();
    } else if (surface) {
        surface_refresh(surface);
        SDL_LockMutex(output.lock);
        SDL_strlcpy(path, screenshot_path, sizeof path);
        screenshot_path[0] = 0;
        SDL_UnlockMutex(output.lock);
        if (path[0]) {
            save_surface(surface, path);
            SDL_SetAtomicInt(&screenshot_waits, 0);
            save_all_surfaces();
            if (getenv("HT_GPU_BATCHES"))
                batch_list = fopen(getenv("HT_GPU_BATCHES"), "w");
        }
        save_every_frame(surface);
        film_frame(surface);
        publish(surface);
    } else {
        commands_flush();
    }
    textures_next_frame();
    texture_packs_next_frame();
    surfaces_next_frame();
    sunlight_next_frame();
    grass_next_frame();
    water_next_frame();
    meadow.waits = meadow.done = false;
    lamps_next_frame();
    world_is_over = false;
    SDL_AddAtomicInt(&frames_drawn, 1);
    change_picture();
    timing_moment(MOMENT_DRAWN, start);
    start = timing_start();
    commands_keep_up();
    timing_end(TIME_DRAWING, start);
    timing_frame();
}

SDL_GPUDevice *gpu_device(void)
{
    return device;
}

int gpu_start(const char *driver)
{
    static const Nv2aRawBackend backend = {
        .clear = clear, .batch = draw_batch, .copy = copy_pixels, .copied = copied,
        .present = present
    };

    const bool debug = getenv("HT_GPU_DEBUG") != NULL;

    /* Vulkan first: Microsoft's shader compiler is slow enough to be seen as a
     * stutter when something new appears. */
    if (!driver)
        device = SDL_CreateGPUDevice(shader_formats(), debug, "vulkan");
    if (!device)
        device = SDL_CreateGPUDevice(shader_formats(), debug, driver);
    if (!device) {
        fprintf(stderr, "[GPU] %s\n", SDL_GetError());
        return 0;
    }
    output.lock = SDL_CreateMutex();
    picture.lock = SDL_CreateMutex();
    known_start(device);
    commands_start(device);
    textures_start(device);
    surfaces_start(device);
    sunlight_start(device);
    grass_start(device);
    water_start(device);
    nv2a_raw_backend_register(&backend);
    fprintf(stderr, "[GPU] drawing with %s, %s\n", SDL_GetGPUDeviceDriver(device),
            SDL_GetStringProperty(SDL_GetGPUDeviceProperties(device),
                                  SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown card"));
    return 1;
}

void gpu_prepare(const char *game_folder, const char *user_folder, const void *xbe, size_t xbe_size)
{
    GpuPicture wanted;

    texture_packs_start(device, game_folder, user_folder);
    SDL_LockMutex(picture.lock);
    wanted = picture.wanted;
    SDL_UnlockMutex(picture.lock);
    if (xbe) {
        shader_list_open(xbe, xbe_size);
        shader_list_learn(wanted.sun, wanted.light, wanted.water);
    }
    known_prepare(user_folder, surfaces_supported((uint32_t)wanted.samples));
    if (xbe) {
        /* F10 changes to the style with all its parts at any time. */
        shader_list_learn(1, 1, 1);
        known_more(true);
        shader_list_learn_rest();
        known_more(false);
    }
}

void gpu_hurry_shaders(void)
{
    known_hurry();
}

void gpu_make_shaders(const char *user_folder, const void *xbe, size_t xbe_size, const int *samples, int count)
{
    enum { PAUSE = 100 /* ms */ };

    shader_list_open(xbe, xbe_size);
    shader_list_learn(1, 1, 1);
    shader_list_learn_rest();
    for (int i = 0; i < count; i++) {
        const SDL_GPUSampleCount wanted = surfaces_supported((uint32_t)samples[i]);
        uint32_t all, left, own;

        if (!i && (own = known_prepare(user_folder, wanted)) != 0)
            fprintf(stderr, "[GPU] %u pipelines that this player needed do not follow from the list\n", own);
        if (i)
            known_ready(wanted);
        known_more(true);
        known_hurry();
        do {
            left = known_left(&all) + !grass_is_made(wanted);
            /* The launcher reads these and keeps them out of its log. */
            fprintf(stderr, "@progress shaders %u %u\n", all * (uint32_t)i + SDL_max(all, left) - left, all * (uint32_t)count);
            SDL_Delay(PAUSE);
        } while (left);
    }
}
