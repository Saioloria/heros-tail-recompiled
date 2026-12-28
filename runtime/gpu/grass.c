#include "grass.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "guest.h"
#include "hash.h"
#include "passes.h"
#include "shader_compiler.h"
#include "shape.h"
#include "surfaces.h"

/* The grounds on which grass grows, by their numbers in texture packs, the same on both discs. Units are the world's: Spyro is
 * about one long. */
static const struct GrassKind { uint32_t texture; float height, width, density; } kinds[] = {
    { 0x34179A01, 0.46f, 0.095f, 26 },          /* Dragon Village */
    { 0xBCB2C543, 0.42f, 0.090f, 24 },          /* Dragon Swamp */
    { 0xC33B5372, 0.46f, 0.095f, 24 },          /* Dragon Shores */
    { 0xB9126184, 0.46f, 0.095f, 24 }, { 0xCFA19ECE, 0.40f, 0.090f, 22 }    /* The Beach */
};

enum { FIRST = 96, PIECES = 2048, KEPT_FRAMES = 900, MOST_BLADES = 120000, NEW_A_FRAME = 60000, SAMPLE_COUNTS = 4 };
static const float range = 48, steepest = 0.62f;
/* Up to where a blade is made of so many vertices. */
static const struct { float distance; uint32_t vertices; } details[] = { { 13, 7 }, { 26, 5 }, { 1000, 3 } };

/* Where a blade grows. */
typedef struct {
    float place[3];
    uint8_t up[4], color[4];
    float uv[2];
    uint8_t chance[4];
} Blade;

/* A field of a piece, with its blades in random order: the first half of them is half as dense everywhere. */
enum { FIELD = 10 };
typedef struct { uint32_t first, count; float middle[3], radius; } Field;

typedef struct {
    uint64_t hash;
    SDL_GPUBuffer *blades;
    Field *fields;
    uint32_t count, used;       /* fields, frame */
    uint32_t since;             /* the frame it was first seen in */
    int planted;
    float middle[3], radius;
} Piece;

typedef struct {
    float matrix[4][4], shadow[3][4];
    float screen[4];            /* what makes -1 to 1 of x and y over w */
    float fog[4], factor[4];    /* of colours */
    float size[4];              /* height, width, range, how many there are in the field */
    float wind[4];              /* seconds, 1 where alpha says how much grass there is, pieces a blade is made of */
    float offset[4], scale[4];
} VertexData;
typedef struct { float fog_color[4], more[4]; } PixelData;

static SDL_GPUDevice *device;
static int wanted;
static SDL_AtomicInt ready;
static SDL_GPUShader *vertex_shader, *pixel_shader;
static SDL_GPUGraphicsPipeline *pipelines[SAMPLE_COUNTS];
static Piece pieces[PIECES];
static uint32_t frame, made_now;

/* A triangle of any other land, with how much of it there is at each corner. */
typedef struct { float place[3][3], cover[3]; } Cover;
enum { COVERS = 1 << 16, LINKS = 1 << 18, SQUARES = 1 << 15, SQUARE = 4, MOST_SQUARES = 400 };

/* The meshes of that kind as they are on the disc, each once. */
enum { MESHES = 4096, MESH_COVERS = 1 << 17 };
static struct { uint64_t name; uint32_t first, count; } meshes[MESHES];
static Cover mesh_covers[MESH_COVERS];
static uint32_t mesh_count, mesh_cover_count;

/* Where they stand: the level parts of them in the world, found by the squares of a grid they reach into. */
static Cover covers[COVERS];
static struct { uint32_t cover, next; } links[LINKS];       /* 0 ends a chain */
static uint32_t squares[SQUARES], cover_count, link_count;
enum { STANDING = 8192 };
static uint64_t standing[STANDING];
static uint32_t standing_count;

/* Those of this frame, until the matrix of the land is known, from which theirs is told. */
enum { DRAWN = 1024 };
static struct { uint32_t mesh; float matrix[4][4]; } drawn[DRAWN];
static uint32_t drawn_count;
static float land[4][4];
static int land_seen;

static const char vertex_source[] =
    "#version 450\n"
    "layout(location = 0) in vec3 root;\n"
    "layout(location = 1) in vec4 normal;\n"
    "layout(location = 2) in vec4 paint;\n"
    "layout(location = 3) in vec2 uv;\n"
    "layout(location = 4) in vec4 chance;\n"
    "layout(std140, set = 1, binding = 0) uniform Grass {\n"
    "    vec4 m[4], shadow[3], screen, fog, factor, size, wind, offset, scale;\n"
    "};\n"
    "layout(location = 0) out vec3 light;\n"
    "layout(location = 1) out vec2 ground;\n"
    "layout(location = 2) out vec3 shadow_at;\n"
    "layout(location = 3) out float clear;\n"
    "void main() {\n"
    "    int parts = int(wind.z);\n"
    "    float t = float(gl_VertexIndex / 2) / float(parts), side = gl_VertexIndex == 2 * parts ? 0.0 : float(gl_VertexIndex & 1) * 2.0 - 1.0;\n"
    "    vec4 p = vec4(root, 1.0) * scale;\n"
    "    float far = (m[0].w * p.x + m[1].w * p.y + m[2].w * p.z + m[3].w * p.w) / 16777.2;\n"
    /* Thinner with the distance. The last ones to go are small already. */
    "    float dense = pow(clamp(1.1 - far / size.z, 0.0, 1.0), 1.8), rank = float(gl_InstanceIndex) / size.w;\n"
    "    float grown = clamp((dense - rank) * 8.0, 0.0, 1.0);\n"
    "    if (wind.y > 0.5) grown *= smoothstep(0.55, 0.90, paint.a);\n"
    "    float height = size.x * (0.55 + 0.9 * chance.y) * grown, wide = size.y * (0.7 + 0.6 * chance.z) * (1.0 + 0.055 * far);\n"
    "    float angle = chance.x * 6.2831853;\n"
    "    vec3 to = vec3(cos(angle), 0.0, sin(angle)), across = vec3(-to.z, 0.0, to.x);\n"
    "    vec3 up = normalize(normal.xyz * 2.0 - 1.0 + vec3(0.0, 1.0, 0.0));\n"
    "    float gust = sin(wind.x * 0.9 + dot(p.xz, vec2(0.11, 0.07))) * 0.5 + 0.5;\n"
    "    vec2 sway = vec2(sin(wind.x * 1.7 + p.x * 0.45 + chance.w * 2.0), cos(wind.x * 1.3 + p.z * 0.5 + chance.w * 2.0)) * (0.05 + 0.13 * gust);\n"
    "    vec3 bend = to * (0.25 + 0.45 * chance.w) + vec3(sway.x + 0.10 * gust, 0.0, sway.y);\n"
    "    p.xyz += up * height * (t - 0.18 * t * t) + bend * height * t * t + across * side * wide * 0.5 * (1.0 - t * 0.75);\n"
    "    vec4 c = m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3];\n"
    "    gl_Position = grown <= 0.0 || c.w <= 1.0 ? vec4(0.0, 0.0, -1.0, 1.0)\n"
    "                                             : vec4(c.x * screen.x + c.w * screen.z, c.y * screen.y + c.w * screen.w, 1.0, c.w);\n"
    /* Far away each is a pixel or less, and what sets one off from the other would only be noise. */
    "    float lively = clamp(1.2 - far / (0.6 * size.z), 0.0, 1.0);\n"
    "    light = min(paint.rgb * factor.rgb, vec3(1.0)) * 2.0 * mix(1.0, (0.80 + 0.48 * t) * (0.90 + 0.20 * chance.z), lively);\n"
    "    light *= mix(vec3(1.0), vec3(1.12, 1.05, 0.78), t * chance.y * lively);\n"
    "    ground = uv + offset.xy;\n"
    "    vec4 r = vec4(root * scale.xyz, 1.0);\n"
    "    shadow_at = vec3(dot(shadow[0], r), dot(shadow[1], r), dot(shadow[2], r));\n"
    "    clear = clamp(clamp(fog.x / max(c.w, 1.0) + fog.y, 0.0, 1.0) * fog.z + fog.w, 0.0, 1.0);\n"
    "}\n";

static const char pixel_source[] =
    "#version 450\n"
    "layout(location = 0) in vec3 light;\n"
    "layout(location = 1) in vec2 ground;\n"
    "layout(location = 2) in vec3 shadow_at;\n"
    "layout(location = 3) in float clear;\n"
    "layout(set = 2, binding = 0) uniform sampler2D picture;\n"
    "layout(set = 2, binding = 1) uniform sampler2D shadow;\n"
    "layout(std140, set = 3, binding = 0) uniform Grass { vec4 fog_color, more; };\n"
    "layout(location = 0) out vec4 result;\n"
    "void main() {\n"
    /* The colour of the ground around it, not of one texel. */
    "    float level = max(log2(float(textureSize(picture, 0).x)) - 4.0, 0.0);\n"
    "    vec3 color = textureLod(picture, ground, level).rgb * light;\n"
    "    if (more.x > 0.5 && shadow_at.z != 0.0) {\n"
    "        vec2 at = shadow_at.xy / shadow_at.z;\n"
    "        if (all(greaterThan(at, vec2(0.0))) && all(lessThan(at, vec2(1.0)))) color *= textureLod(shadow, at, 0.0).rgb;\n"
    "    }\n"
    "    result = vec4(mix(fog_color.rgb, min(color, vec3(1.0)), clear), 0.5);\n"
    "}\n";

static SDL_GPUGraphicsPipeline *make_pipeline(SDL_GPUSampleCount samples)
{
    const SDL_GPUVertexBufferDescription blades = { .pitch = sizeof(Blade), .input_rate = SDL_GPU_VERTEXINPUTRATE_INSTANCE };
    const SDL_GPUVertexAttribute attributes[] = {
        { 0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Blade, place) }, { 1, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(Blade, up) },
        { 2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(Blade, color) }, { 3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Blade, uv) },
        { 4, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(Blade, chance) }
    };
    const SDL_GPUColorTargetDescription color = {
        .format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
        .blend_state = { .enable_color_write_mask = true, .color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B }
    };
    const SDL_GPUGraphicsPipelineCreateInfo info = {
        .vertex_shader = vertex_shader, .fragment_shader = pixel_shader, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP,
        .vertex_input_state = { &blades, 1, attributes, SDL_arraysize(attributes) },
        .rasterizer_state = { .enable_depth_clip = false },
        .multisample_state = { .sample_count = samples },
        .depth_stencil_state = { .compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL, .enable_depth_test = true, .enable_depth_write = true },
        .target_info = { .color_target_descriptions = &color, .num_color_targets = 1, .has_depth_stencil_target = true,
                         .depth_stencil_format = surfaces_depth_format() }
    };
    SDL_GPUGraphicsPipeline *made = SDL_CreateGPUGraphicsPipeline(device, &info);

    if (!made)
        fprintf(stderr, "[STYLE] no grass: %s\n", SDL_GetError());
    return made;
}

static int SDLCALL make_shaders(void *unused)
{
    (void)unused;
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    vertex_shader = shader_compile(device, SDL_GPU_SHADERSTAGE_VERTEX, vertex_source, 0, 1);
    pixel_shader = shader_compile(device, SDL_GPU_SHADERSTAGE_FRAGMENT, pixel_source, 2, 1);
    SDL_SetAtomicInt(&ready, vertex_shader && pixel_shader);
    return 0;
}

void grass_start(SDL_GPUDevice *gpu)
{
    SDL_Thread *thread;

    device = gpu;
    thread = SDL_CreateThread(make_shaders, "grass", NULL);
    if (thread)
        SDL_DetachThread(thread);
    else
        make_shaders(NULL);
}

void grass_set(int level)
{
    wanted = level;
}

static uint32_t square_of(int x, int z)
{
    return ((uint32_t)x * 73856093u ^ (uint32_t)z * 19349663u) % SQUARES;
}

static int grid(float place)
{
    return (int)floorf(place / SQUARE);
}

/* Enters a piece of other land into the grid. */
static void enter(uint32_t number)
{
    const Cover *cover = &covers[number];
    int low[2], high[2];

    for (int k = 0; k < 2; k++) {
        const float a = cover->place[0][2 * k], b = cover->place[1][2 * k], c = cover->place[2][2 * k];

        low[k] = grid(SDL_min(a, SDL_min(b, c)));
        high[k] = grid(SDL_max(a, SDL_max(b, c)));
    }
    if ((high[0] - low[0] + 1) * (high[1] - low[1] + 1) > MOST_SQUARES)
        return;
    for (int x = low[0]; x <= high[0]; x++)
        for (int z = low[1]; z <= high[1]; z++) {
            uint32_t *first = &squares[square_of(x, z)];

            if (link_count + 1 >= LINKS)
                return;
            links[++link_count].cover = number;
            links[link_count].next = *first;
            *first = link_count;
        }
}

/* Grass that stands already where something came into sight. */
static void plant_again(const float low[3], const float high[3])
{
    for (int i = 0; i < PIECES; i++) {
        Piece *piece = &pieces[i];
        int near_by = piece->hash > 1 && piece->planted && piece->count;

        for (int k = 0; k < 3; k++)
            near_by &= piece->middle[k] + piece->radius > low[k] && piece->middle[k] - piece->radius < high[k];
        if (near_by)
            piece->planted = 0;
    }
}

static void forget_covers(void)
{
    memset(squares, 0, sizeof squares);
    memset(standing, 0, sizeof standing);
    standing_count = cover_count = link_count = 0;
}

/* The columns for x, y and w of a matrix, turned round: from the screen back to the world. */
static int invert(const float m[4][4], float out[3][3])
{
    static const int column[3] = { 0, 1, 3 };
    float a[3][3], size = 0;

    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            a[i][k] = m[i][column[k]] / SHAPE_W;
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++) {
            const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, k1 = (k + 1) % 3, k2 = (k + 2) % 3;

            out[k][i] = a[i1][k1] * a[i2][k2] - a[i1][k2] * a[i2][k1];
        }
    for (int k = 0; k < 3; k++)
        size += a[0][k] * out[k][0];
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            out[i][k] /= size;
    return fabsf(size) > 1e-6f;
}

/* Where a mesh with a matrix of its own stands: three rows for the axes and one for the middle. */
static void find_stand(const float own[4][4], const float back[3][3], float stand[4][3])
{
    static const int column[3] = { 0, 1, 3 };

    for (int row = 0; row < 4; row++)
        for (int k = 0; k < 3; k++) {
            stand[row][k] = 0;
            for (int c = 0; c < 3; c++)
                stand[row][k] += (own[row][column[c]] - (row == 3 ? land[3][column[c]] : 0)) / SHAPE_W * back[c][k];
        }
}

static void put_down(uint32_t mesh, const float stand[4][3])
{
    float low[3] = { 1e30f, 1e30f, 1e30f }, high[3] = { -1e30f, -1e30f, -1e30f };
    const uint32_t first = cover_count;

    for (uint32_t i = 0; i < meshes[mesh].count && cover_count < COVERS; i++) {
        const Cover *from = &mesh_covers[meshes[mesh].first + i];
        Cover *to = &covers[cover_count];
        float a[3], b[3], up, across;

        *to = *from;
        for (int c = 0; c < 3; c++)
            for (int k = 0; k < 3; k++) {
                to->place[c][k] = stand[3][k];
                for (int axis = 0; axis < 3; axis++)
                    to->place[c][k] += from->place[c][axis] * stand[axis][k];
            }
        for (int k = 0; k < 3; k++) {
            a[k] = to->place[1][k] - to->place[0][k];
            b[k] = to->place[2][k] - to->place[0][k];
        }
        up = fabsf(a[2] * b[0] - a[0] * b[2]);
        across = SDL_max(fabsf(a[1] * b[2] - a[2] * b[1]), fabsf(a[0] * b[1] - a[1] * b[0]));
        /* Only what is about level can lie on grass. */
        if (up < 1e-4f || up < across)
            continue;
        for (int c = 0; c < 3; c++)
            for (int k = 0; k < 3; k++) {
                low[k] = SDL_min(low[k], to->place[c][k]);
                high[k] = SDL_max(high[k], to->place[c][k]);
            }
        cover_count++;
    }
    /* Gems and other small things come and go. */
    if (cover_count == first || SDL_max(high[0] - low[0], high[2] - low[2]) < 1.5f) {
        cover_count = first;
        return;
    }
    for (uint32_t i = first; i < cover_count; i++)
        enter(i);
    plant_again(low, high);
}

static void sort_drawn(void)
{
    float back[3][3];

    for (uint32_t i = 0; land_seen && invert(land, back) && i < drawn_count; i++) {
        float stand[4][3];
        int32_t spot[4];
        uint64_t name;
        uint32_t at;

        find_stand(drawn[i].matrix, back, stand);
        for (int k = 0; k < 3; k++)
            spot[k] = (int32_t)floorf(stand[3][k] + 0.5f);
        spot[3] = (int32_t)drawn[i].mesh;
        name = hash_bytes(spot, sizeof spot, 11) | 1;
        for (at = (uint32_t)(name >> 20) % STANDING; standing[at] && standing[at] != name; at = (at + 1) % STANDING)
            continue;
        if (standing[at])
            continue;
        /* Most of it belongs to another level by now. */
        if (++standing_count > STANDING / 2 || cover_count > COVERS * 3 / 4 || link_count > LINKS * 3 / 4) {
            forget_covers();
            break;
        }
        standing[at] = name;
        put_down(drawn[i].mesh, stand);
    }
    drawn_count = 0;
    land_seen = 0;
}

static void clear_piece(Piece *piece)
{
    if (piece->blades)
        SDL_ReleaseGPUBuffer(device, piece->blades);
    SDL_free(piece->fields);
    piece->blades = NULL;
    piece->fields = NULL;
    piece->count = 0;
}

void grass_next_frame(void)
{
    frame++;
    made_now = 0;
    sort_drawn();
    if (frame % 64)
        return;
    for (int i = 0; i < PIECES; i++)
        if (pieces[i].hash && pieces[i].used + KEPT_FRAMES < frame) {
            clear_piece(&pieces[i]);
            pieces[i].hash = 1;         /* its place can be taken, but what is behind it has to be found */
        }
}

static uint32_t chance(uint32_t *state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

static float part(uint32_t *state)
{
    return (float)(chance(state) >> 8) / 16777216.0f;
}

/* A corner of the land as the game has it. */
typedef struct { float place[3], normal[3], uv[2]; uint8_t color[4]; } Corner;

static const uint8_t *of_corner(const Nv2aRawBatch *batch, int attribute, uint32_t index, size_t size)
{
    const Nv2aAttribute *from = &batch->attributes[attribute];
    const uint32_t offset = from->offset + index * from->stride;

    if (!from->size)
        return NULL;
    if (batch->inline_data)
        return offset + size <= batch->inline_bytes ? (const uint8_t *)batch->inline_data + offset : NULL;
    return guest_memory(offset, size);
}

/* How much of something else lies on a place or closely above it, 0 to 1. */
static float cover_over(const float place[3])
{
    static const float below = 0.08f, above = 0.55f;
    float most = 0;

    for (uint32_t i = squares[square_of(grid(place[0]), grid(place[2]))]; i; i = links[i].next) {
        const Cover *cover = &covers[links[i].cover];
        const float (*c)[3] = cover->place;
        const float x1 = c[1][0] - c[0][0], z1 = c[1][2] - c[0][2], x2 = c[2][0] - c[0][0], z2 = c[2][2] - c[0][2];
        const float x = place[0] - c[0][0], z = place[2] - c[0][2], area = x1 * z2 - x2 * z1;
        const float a = (x * z2 - x2 * z) / area, b = (x1 * z - x * z1) / area;
        float height;

        if (!(a >= -0.01f && b >= -0.01f && a + b <= 1.01f))
            continue;
        height = c[0][1] + a * (c[1][1] - c[0][1]) + b * (c[2][1] - c[0][1]) - place[1];
        if (height > -below && height < above)
            most = SDL_max(most, cover->cover[0] + a * (cover->cover[1] - cover->cover[0]) + b * (cover->cover[2] - cover->cover[0]));
    }
    return most;
}

static int read_corner(const Nv2aRawBatch *batch, uint32_t index, Corner *corner)
{
    const uint8_t *place = of_corner(batch, 0, index, 12), *normal = of_corner(batch, 1, index, 4), *color = of_corner(batch, 2, index, 4),
                  *uv = of_corner(batch, 3, index, 8);
    uint32_t bits;

    if (!place || !normal || !color || !uv)
        return 0;
    memcpy(corner->place, place, 12);
    memcpy(&bits, normal, 4);
    corner->normal[0] = (float)((int32_t)(bits << 21) >> 21) / 1023.0f;
    corner->normal[1] = (float)((int32_t)(bits << 10) >> 21) / 1023.0f;
    corner->normal[2] = (float)((int32_t)bits >> 22) / 511.0f;
    memcpy(corner->uv, uv, 8);
    corner->color[0] = color[2];
    corner->color[1] = color[1];
    corner->color[2] = color[0];
    corner->color[3] = color[3];
    return 1;
}

static uint8_t to_byte(float value)
{
    return (uint8_t)SDL_clamp(value * 255.0f + 0.5f, 0.0f, 255.0f);
}

/* Lets blades grow on a triangle, as many as its size asks for. */
static uint32_t plant(const Corner corners[3], float density, uint32_t *state, Blade *blades, uint32_t room)
{
    float side[2][3], cross[3], area, up;
    uint32_t count;

    for (int k = 0; k < 3; k++) {
        side[0][k] = corners[1].place[k] - corners[0].place[k];
        side[1][k] = corners[2].place[k] - corners[0].place[k];
    }
    cross[0] = side[0][1] * side[1][2] - side[0][2] * side[1][1];
    cross[1] = side[0][2] * side[1][0] - side[0][0] * side[1][2];
    cross[2] = side[0][0] * side[1][1] - side[0][1] * side[1][0];
    area = 0.5f * sqrtf(cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2]);
    up = area > 0 ? fabsf(cross[1]) / (2 * area) : 0;
    if (up < steepest)
        return 0;
    count = SDL_min((uint32_t)(area * density + part(state)), room);
    for (uint32_t i = 0, tries = count; tries; tries--) {
        float share[3], a = part(state), b = part(state);

        if (a + b > 1) {
            a = 1 - a;
            b = 1 - b;
        }
        share[0] = 1 - a - b;
        share[1] = a;
        share[2] = b;
        memset(&blades[i], 0, sizeof blades[i]);
        for (int c = 0; c < 3; c++) {
            for (int k = 0; k < 3; k++)
                blades[i].place[k] += share[c] * corners[c].place[k];
            for (int k = 0; k < 2; k++)
                blades[i].uv[k] += share[c] * corners[c].uv[k];
        }
        for (int k = 0; k < 4; k++) {
            blades[i].up[k] = k < 3 ? to_byte(0.5f + 0.5f * (share[0] * corners[0].normal[k] + share[1] * corners[1].normal[k] + share[2] * corners[2].normal[k])) : 0;
            blades[i].color[k] = to_byte((share[0] * corners[0].color[k] + share[1] * corners[1].color[k] + share[2] * corners[2].color[k]) / 255.0f);
            blades[i].chance[k] = (uint8_t)chance(state);
        }
        /* The edge of a path is not sharp. */
        if (cover_over(blades[i].place) > 0.10f + 0.40f * part(state))
            count--;
        else
            i++;
    }
    return count;
}

static SDL_GPUBuffer *upload(const Blade *blades, uint32_t count)
{
    const uint32_t size = count * (uint32_t)sizeof *blades;
    const SDL_GPUBufferCreateInfo info = { SDL_GPU_BUFFERUSAGE_VERTEX, size, 0 };
    const SDL_GPUTransferBufferCreateInfo transfer_info = { SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, size, 0 };
    SDL_GPUBuffer *buffer = SDL_CreateGPUBuffer(device, &info);
    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(device, &transfer_info);
    void *memory = transfer ? SDL_MapGPUTransferBuffer(device, transfer, false) : NULL;
    SDL_GPUCommandBuffer *commands = memory && buffer ? SDL_AcquireGPUCommandBuffer(device) : NULL;

    if (commands) {
        SDL_GPUCopyPass *copy;

        memcpy(memory, blades, size);
        SDL_UnmapGPUTransferBuffer(device, transfer);
        copy = SDL_BeginGPUCopyPass(commands);
        SDL_UploadToGPUBuffer(copy, &(SDL_GPUTransferBufferLocation){ transfer, 0 }, &(SDL_GPUBufferRegion){ buffer, 0, size }, false);
        SDL_EndGPUCopyPass(copy);
        SDL_SubmitGPUCommandBuffer(commands);
    }
    if (transfer)
        SDL_ReleaseGPUTransferBuffer(device, transfer);
    return buffer;
}

static int field_of(float place)
{
    return (int)floorf(place / FIELD) & 0xFFFF;
}

static uint32_t field_name(const Blade *blade)
{
    return (uint32_t)field_of(blade->place[0]) << 16 | (uint32_t)field_of(blade->place[2]);
}

static int SDLCALL by_field(const void *a, const void *b)
{
    const uint32_t one = field_name(a), other = field_name(b);

    return (one > other) - (one < other);
}

static void measure(const Blade *blades, uint32_t count, float middle[3], float *radius)
{
    float low[3], high[3], size = 0;

    memcpy(low, blades[0].place, sizeof low);
    memcpy(high, blades[0].place, sizeof high);
    for (uint32_t i = 1; i < count; i++)
        for (int k = 0; k < 3; k++) {
            low[k] = SDL_min(low[k], blades[i].place[k]);
            high[k] = SDL_max(high[k], blades[i].place[k]);
        }
    for (int k = 0; k < 3; k++) {
        middle[k] = (low[k] + high[k]) / 2;
        size += (high[k] - low[k]) * (high[k] - low[k]) / 4;
    }
    /* And their height. */
    *radius = sqrtf(size) + 0.8f;
}

/* Blades of the same field one after the other, in each in random order. */
static int lay_out_fields(Piece *piece, Blade *blades, uint32_t count, uint32_t *state)
{
    uint32_t fields = 0, first = 0;

    SDL_qsort(blades, count, sizeof *blades, by_field);
    for (uint32_t i = 0; i < count; i++)
        fields += !i || field_name(&blades[i]) != field_name(&blades[i - 1]);
    piece->fields = SDL_malloc(fields * sizeof *piece->fields);
    if (!piece->fields)
        return 0;
    for (uint32_t i = 1; i <= count; i++) {
        Field *field = &piece->fields[piece->count];

        if (i < count && field_name(&blades[i]) == field_name(&blades[first]))
            continue;
        field->first = first;
        field->count = i - first;
        measure(blades + first, field->count, field->middle, &field->radius);
        for (uint32_t k = field->count - 1; k; k--) {
            const uint32_t other = first + chance(state) % (k + 1);
            const Blade blade = blades[first + k];

            blades[first + k] = blades[other];
            blades[other] = blade;
        }
        piece->count++;
        first = i;
    }
    return 1;
}

static void grow(Piece *piece, const Nv2aRawBatch *batch, float density)
{
    enum { TRIANGLES = 5, TRIANGLE_STRIP };
    static Blade blades[MOST_BLADES];
    uint32_t state = (uint32_t)piece->hash | 1, count = 0;

    clear_piece(piece);
    if (batch->primitive != TRIANGLES && batch->primitive != TRIANGLE_STRIP)
        return;
    for (uint32_t i = 0; i + 2 < batch->count; i += batch->primitive == TRIANGLES ? 3 : 1) {
        const uint32_t *index = batch->indices + i;
        Corner corners[3];

        if (index[0] == index[1] || index[1] == index[2] || index[0] == index[2])
            continue;
        if (read_corner(batch, index[0], &corners[0]) && read_corner(batch, index[1], &corners[1]) && read_corner(batch, index[2], &corners[2]))
            count += plant(corners, density, &state, blades + count, MOST_BLADES - count);
    }
    if (!count || !lay_out_fields(piece, blades, count, &state))
        return;
    measure(blades, count, piece->middle, &piece->radius);
    piece->blades = upload(blades, count);
    if (!piece->blades)
        clear_piece(piece);
    made_now += count;
}

static uint64_t name_of(const Nv2aRawBatch *batch)
{
    uint32_t first = UINT32_MAX, last = 0;
    const uint8_t *data;
    uint64_t hash;
    size_t size;

    for (uint32_t i = 0; i < batch->count; i++) {
        first = SDL_min(first, batch->indices[i]);
        last = SDL_max(last, batch->indices[i]);
    }
    size = (size_t)(last - first + 1) * batch->attributes[0].stride;
    data = of_corner(batch, 0, first, size);
    if (!data)
        return 0;
    hash = hash_bytes(data, size, batch->primitive);
    data = of_corner(batch, 2, first, (size_t)(last - first + 1) * 4);
    if (data)
        hash = hash_bytes(data, (size_t)(last - first + 1) * 4, hash);
    return hash_bytes(batch->indices, batch->count * sizeof *batch->indices, hash) | 2;
}

static Piece *find_piece(const Nv2aRawBatch *batch, float density)
{
    const uint64_t hash = name_of(batch);
    Piece *free_one = NULL;

    for (uint32_t i = 0; hash && i < 64; i++) {
        Piece *piece = &pieces[(hash + i) % PIECES];

        if (piece->hash == hash) {
            piece->used = frame;
            /* A new level would stand still while everything grows at once. */
            if (!piece->planted && piece->since != frame && made_now <= NEW_A_FRAME) {
                piece->planted = 1;
                grow(piece, batch, density);
            }
            return piece;
        }
        if (!free_one && piece->hash <= 1)
            free_one = piece;
        if (!piece->hash)
            break;
    }
    if (!free_one)
        return NULL;
    *free_one = (Piece){ .hash = hash, .used = frame, .since = frame };
    return free_one;
}

static const struct GrassKind *kind_of(uint32_t texture)
{
    for (size_t i = 0; i < SDL_arraysize(kinds); i++)
        if (kinds[i].texture == texture)
            return &kinds[i];
    return NULL;
}

/* The place of a mesh among those that are known, or MESHES. */
static uint32_t find_mesh(const Nv2aRawBatch *batch, int soft)
{
    enum { TRIANGLES = 5 };
    const uint64_t name = name_of(batch);
    uint32_t at;

    if (!name)
        return MESHES;
    for (at = (uint32_t)(name >> 20) % MESHES; meshes[at].name && meshes[at].name != name; at = (at + 1) % MESHES)
        continue;
    if (meshes[at].name)
        return at;
    if (++mesh_count > MESHES / 2 || mesh_cover_count + batch->count > MESH_COVERS) {
        memset(meshes, 0, sizeof meshes);
        mesh_count = mesh_cover_count = 0;
        forget_covers();
        drawn_count = 0;
        return MESHES;
    }
    meshes[at].name = name;
    meshes[at].first = mesh_cover_count;
    for (uint32_t k = 0; k + 2 < batch->count; k += batch->primitive == TRIANGLES ? 3 : 1) {
        Cover *cover = &mesh_covers[mesh_cover_count];
        int whole = 1;

        for (uint32_t c = 0; whole && c < 3; c++) {
            const uint8_t *place = of_corner(batch, 0, batch->indices[k + c], 12), *color = of_corner(batch, 2, batch->indices[k + c], 4);

            whole = place && color;
            if (whole) {
                memcpy(cover->place[c], place, 12);
                cover->cover[c] = soft ? (float)color[3] / 255 : 1;
            }
        }
        mesh_cover_count += whole != 0;
    }
    meshes[at].count = mesh_cover_count - meshes[at].first;
    return at;
}

void grass_covered(const Nv2aRawBatch *batch, uint32_t texture_id, int soft)
{
    /* A corner of a mesh from the disc. What the game makes anew in every frame, such as sparks, has another size. */
    enum { TRIANGLES = 5, TRIANGLE_STRIP, CORNER = 24 };
    const int fits = !batch->inline_data && batch->attributes[0].stride == CORNER && (batch->primitive == TRIANGLES || batch->primitive == TRIANGLE_STRIP);
    uint32_t mesh;

    if (!wanted || !fits || drawn_count == DRAWN || kind_of(texture_id))
        return;
    mesh = find_mesh(batch, soft);
    if (mesh == MESHES || !meshes[mesh].count)
        return;
    drawn[drawn_count].mesh = mesh;
    memcpy(drawn[drawn_count++].matrix, batch->constants[FIRST], sizeof drawn[0].matrix);
}

/* How far away a ball is, or a negative number when the picture has nothing of it. */
static float ball_ahead(const float matrix[4][4], const float middle[3], float radius)
{
    float at[4];

    for (int k = 0; k < 4; k++)
        at[k] = matrix[0][k] * middle[0] + matrix[1][k] * middle[1] + matrix[2][k] * middle[2] + matrix[3][k];
    for (int axis = 0; axis < 2; axis++)
        for (int way = -1; way <= 1; way += 2) {
            float side[3], length = 0;

            for (int row = 0; row < 3; row++) {
                side[row] = matrix[row][3] + (float)way * matrix[row][axis];
                length += side[row] * side[row];
            }
            if (at[3] + (float)way * at[axis] < -radius * sqrtf(length))
                return -1;
        }
    return SDL_max(at[3] / SHAPE_W - radius, 0);
}

int grass_draw(const GrassDraw *draw)
{
    enum { VIEWPORT_SCALE = FIRST - 38, VIEWPORT_OFFSET = FIRST - 37, SHADOW = FIRST + 25, FACTOR = FIRST + 11, OFFSET = FIRST + 29, SCALE = FIRST + 74, FOG = FIRST + 13 };
    const float (*c)[4] = draw->batch->constants;
    const struct GrassKind *kind = wanted ? kind_of(draw->texture_id) : NULL;
    const SDL_GPUSampleCount samples = surfaces_samples();
    const float share = wanted > 1 ? 1 : 0.5f;
    SDL_GPUTextureSamplerBinding textures[2];
    VertexData vertex;
    PixelData pixel;
    const Piece *piece;
    int any = 0;

    if (!kind || !SDL_GetAtomicInt(&ready))
        return 0;
    if (!pipelines[samples] && !(pipelines[samples] = make_pipeline(samples)))
        return 0;
    memcpy(land, c[FIRST], sizeof land);
    land_seen = 1;
    piece = find_piece(draw->batch, kind->density);
    if (!piece || !piece->count)
        return 0;

    memset(&vertex, 0, sizeof vertex);
    memcpy(vertex.matrix, c[FIRST], sizeof vertex.matrix);
    memcpy(vertex.shadow, c[SHADOW], sizeof vertex.shadow);
    memcpy(vertex.factor, c[FACTOR], sizeof vertex.factor);
    memcpy(vertex.offset, c[OFFSET], sizeof vertex.offset);
    memcpy(vertex.scale, c[SCALE], sizeof vertex.scale);
    /* As vertex_shader.c does it with the program's own transform. */
    vertex.screen[0] = c[VIEWPORT_SCALE][0] * draw->vertex->screen[0];
    vertex.screen[1] = -c[VIEWPORT_SCALE][1] * draw->vertex->screen[1];
    vertex.screen[2] = (c[VIEWPORT_OFFSET][0] + draw->vertex->screen[3]) * draw->vertex->screen[0] - 1;
    vertex.screen[3] = 1 - (c[VIEWPORT_OFFSET][1] + draw->vertex->screen[3]) * draw->vertex->screen[1];
    vertex.fog[0] = c[FOG][0];
    vertex.fog[1] = c[FOG][1];
    vertex.fog[2] = draw->vertex->fog[3] != 0 ? draw->vertex->fog[1] : 0;
    vertex.fog[3] = draw->vertex->fog[3] != 0 ? draw->vertex->fog[0] - 1 : 1;
    vertex.size[0] = kind->height;
    vertex.size[1] = kind->width;
    vertex.size[2] = range;
    vertex.wind[0] = (float)(SDL_GetTicks() % 3600000) / 1000;
    vertex.wind[1] = draw->is_layer != 0;
    memcpy(pixel.fog_color, draw->pixel->fog_color, sizeof pixel.fog_color);
    memset(pixel.more, 0, sizeof pixel.more);
    pixel.more[0] = draw->texture_count > 1;
    textures[0] = draw->textures[0];
    textures[1] = draw->textures[draw->texture_count > 1];

    for (uint32_t i = 0; i < piece->count; i++) {
        const Field *field = &piece->fields[i];
        const float ahead = ball_ahead(&c[FIRST], field->middle, field->radius);
        const float dense = ahead < 0 ? 0 : powf(SDL_clamp(1.1f - ahead / range, 0.0f, 1.0f), 1.8f) * share;
        const uint32_t count = (uint32_t)((float)field->count * dense);
        int detail = 0;

        if (!count)
            continue;
        if (!any) {
            pass_pipeline(pipelines[samples], 1);
            pass_pixel_data(&pixel, sizeof pixel);
            pass_textures(textures, 2);
        }
        any = 1;
        while (ahead > details[detail].distance)
            detail++;
        vertex.size[3] = (float)field->count * share;
        vertex.wind[2] = (float)(details[detail].vertices / 2);
        pass_vertex_data(0, &vertex, sizeof vertex);
        pass_draw_instances(piece->blades, field->first * (uint32_t)sizeof(Blade), details[detail].vertices, count);
    }
    return any;
}
