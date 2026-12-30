#include "grass.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "commands.h"
#include "lamps.h"
#include "passes.h"
#include "shader_compiler.h"
#include "sunlight.h"
#include "surfaces.h"

enum { STEPS = 20, SPARED = 96, TOUCHES = 24 };

/* The block "Grass", in std140 layout. */
typedef struct {
    float matrix[4][4], scale[4], offset[4];    /* the camera's, and Direct3D's way to the screen */
    float screen[4], wide[4], fog[4];           /* as in VertexUniforms */
    float fade[4];                              /* what fog goes by, the time for the wind, how far the grass has grown */
    float eye[4];                               /* and how far away the last of it is */
    float light[4], shade[4], tint[4], sun[4];  /* as in SunPixel, and what the land is multiplied by */
    float state[4];                             /* how much of `open` counts, whether there is a sun, how far away all of it is there, how many lamps */
    float touched[4];                           /* how many of these, and how far a tuft spreads */
    float touches[TOUCHES][4];                  /* where something stands or walked, and how much of that is still seen */
    float ways[TOUCHES][4];                     /* which way it went, how far around it reaches, and how low the grass is there */
} GrassVertex;

typedef struct { float fog_color[4]; } GrassPixel;

/* A corner of a blade: which side and how far up, where it stands in its tuft, which way it leans, how high it is and how far it leans, a shade
 * of its own, and how far away the blade is left out. */
typedef struct { float side, up, x, z, sine, cosine, high, lean, shade, ends; } Corner;

enum { NEAR, MIDDLE, FAR, SHAPES };
typedef struct { SDL_GPUBuffer *corners, *indices; uint32_t count; } Shape;

struct GrassLevel {
    MeadowPart *parts;
    uint32_t part_count;
    SDL_GPUBuffer *points;
};

static SDL_GPUDevice *device;
static SDL_Mutex *lock;
static struct { GrassLevel *level; bool changed; } next[SUN_LEVELS];
static GrassLevel *shown[SUN_LEVELS];
static int strength;
static SDL_GPUSampler *sampler;
static struct { float at[3], way[2]; float age; } steps[STEPS];
static int step_count;
static struct { float at[3], seen; bool here; } spared[SPARED];   /* gems, and how far the grass has gone down for them */
static double blown;
static SDL_SpinLock steps_lock;

/* Made on a thread of its own, with and without the shadows of figures. */
static Shape shapes[SHAPES];
static SDL_GPUGraphicsPipeline *pipelines[4][2];
static SDL_AtomicInt made[4], making;

/* How far each shape goes. A blade that the next one lacks shrinks before that. */
static const float shape_ends[SHAPES] = { 11, 24, 1000 };

/* ---- shaders ---- */

static const char *const vertex_text =
    "layout(std140, set = 1, binding = 0) uniform Grass {\n"
    "    mat4 matrix; vec4 scale, offset, screen, wide, fog, fade, eye, light, shade, tint, sun, state, touched, touches[TOUCHES], ways[TOUCHES];\n"
    "};\n"
    "layout(std140, set = 1, binding = 1) uniform Lamps { vec4 lamp_at[LAMPS], lamp_color[LAMPS], lamp_count, ground, ground_size; };\n"
    "layout(location = 0) in vec4 corner;\nlayout(location = 1) in vec4 form;\nlayout(location = 7) in vec2 own;\n"
    "layout(location = 2) in vec3 at;\nlayout(location = 3) in vec4 color;\nlayout(location = 4) in vec4 known;\n"
    "layout(location = 5) in vec4 leans;\nlayout(location = 6) in vec4 more;\nlayout(location = 8) in vec4 healed;\n"
    "layout(location = 0) out vec3 lit;\nlayout(location = 1) out vec3 shaded;\nlayout(location = 2) out vec3 sun_at;\n"
    "layout(location = 3) out vec4 on;\nlayout(location = 4) out float fog_amount;\n"
    "float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }\n"
    /* Gusts that run over the meadow, waves in them, and a little trembling. The time begins again after 200 pi, which none of them notices.
     * The third is how strong the gust is. */
    "vec3 wind(vec2 p) {\n"
    "    float t = fade.z;\n"
    "    float gust = 0.5 + 0.5 * sin(dot(p, vec2(0.13, 0.08)) - t * 0.95 + 1.7 * sin(dot(p, vec2(-0.05, 0.12)) + t * 0.23));\n"
    "    float wave = sin(dot(p, vec2(0.62, 0.38)) - t * 2.1 + 1.2 * sin(p.y * 0.41 - p.x * 0.17 + t * 0.7));\n"
    "    gust *= gust;\n"
    "    return vec3(vec2(0.82, 0.57) * (0.08 + 0.42 * gust * (0.62 + 0.38 * wave)) + vec2(-0.57, 0.82) * 0.06 * sin(dot(p, vec2(-1.7, 1.3)) + t * 3.1), gust * (0.6 + 0.4 * wave));\n"
    "}\n"
    /* What is trodden down: which way, and how much. */
    "vec3 trodden(vec3 p) {\n"
    "    vec3 sum = vec3(0.0);\n"
    "    for (int i = 0; i < int(touched.x); i++) {\n"
    "        vec3 off = p - touches[i].xyz;\n"
    "        float away = length(off.xz), much = touches[i].w * (1.0 - smoothstep(0.2 * ways[i].z, ways[i].z, away)) * (1.0 - smoothstep(0.4, 1.3, abs(off.y)));\n"
    "        sum.xy += (off.xz / max(away, 0.08) + ways[i].xy) * much;\n"
    "        sum.z = max(sum.z, much * ways[i].w);\n"
    "    }\n"
    "    return vec3(sum.xy / max(length(sum.xy), 1.0), sum.z);\n"
    "}\n"
    "float fog_factor(float d) {\n"
    "    int mode = int(fog.z);\n"
    "    float f;\n"
    "    if (fog.w == 0.0)\n"
    "        return 1.0;\n"
    "    if (mode == 0 || mode == 2)\n"
    "        f = fog.x + exp2(d * fog.y * 16.0) - 1.5;\n"
    "    else if (mode == 1 || mode == 3)\n"
    "        f = fog.x + exp2(-d * d * fog.y * fog.y * 32.0) - 1.5;\n"
    "    else\n"
    "        f = fog.x + d * fog.y - 1.0;\n"
    "    return clamp(mode >= 2 && mode <= 4 ? abs(f) : f, 0.0, 1.0);\n"
    "}\n"
    "vec3 upright() { return normalize(vec3(leans.x, sqrt(max(1.0 - dot(leans.xy, leans.xy), 0.05)), leans.y)); }\n"
    /* As the shader of the land has it, for the ground below. */
    "void shine() {\n"
    "    vec3 painted = min(mix(color.rgb, healed.rgb, touched.z) * mix(1.0, more.x * 255.0 / 128.0, state.x), 1.0), normal = upright();\n"
    "    float paint = mix(known.z, healed.a, touched.z) * 255.0 / 128.0, open = smoothstep(0.05, 0.25, known.y) * state.y;\n"
    "    vec3 bare = painted * 0.5;\n"
    "    float warm = clamp((bare.r - bare.b) / max(bare.r, 0.01), 0.0, 1.0) * step(bare.g, bare.r), grey = dot(shade.rgb, vec3(0.3, 0.59, 0.11));\n"
    "    vec3 dark = mix(vec3(1.0), mix(shade.rgb, vec3(1.12, 0.94, 0.80) * grey, warm), smoothstep(light.w, shade.w, paint));\n"
    "    vec3 day = mix(light.rgb, vec3(1.0), smoothstep(0.9, 1.25, max(painted.r, max(painted.g, painted.b))));\n"
    "    lit = painted * mix(vec3(1.0), mix(dark, day, known.x), open) * tint.rgb;\n"
    "    shaded = painted * mix(vec3(1.0), dark * 0.7, open) * tint.rgb;\n"
    "    vec3 glow = vec3(0.0);\n"
    "    for (int i = 0; i < int(lamp_count.x * state.w); i++) {\n"
    "        vec3 to = lamp_at[i].xyz - at, own = lamp_color[i].rgb;\n"
    "        float square = dot(to, to), fades = 1.0 - square * lamp_at[i].w;\n"
    "        if (fades <= 0.0)\n"
    "            continue;\n"
    "        fades *= fades / (1.0 + square * lamp_color[i].w);\n"
    "        own += (max(own.r, max(own.g, own.b)) - own) * (0.12 + 0.3 * fades * fades);\n"
    "        glow += own * fades * (0.6 + 0.4 * dot(normal, to) / (sqrt(square) + 0.5));\n"
    "    }\n"
    "    glow *= painted / max(paint * 0.5, 0.1);\n"
    "    lit += glow;\n"
    "    shaded += glow;\n"
    "}\n"
    "void place(vec3 world) {\n"
    "    vec4 p = matrix * vec4(world, 1.0);\n"
    "    vec2 pixel = p.xy * scale.xy + (offset.xy + screen.w) * p.w;\n"
    "    gl_Position = vec4((pixel.x * screen.x - p.w) * wide.x + wide.y * p.w, p.w - pixel.y * screen.y, p.w > 0.0 && p.w < 1.0 ? p.w : 1.0, p.w);\n"
    "    fog_amount = fog_factor(clamp(fade.x / max(p.w, 1.0) + fade.y, 0.0, 1.0));\n"
    "    sun_at = at + vec3(0.0, 0.05, 0.0);\n"
    "}\n"
    "void main() {\n"
    "    float rank = known.w, away = distance(at, eye.xyz), far = mix(eye.w, state.z, pow(rank, 0.45)), much = color.a;\n"
    "    float keep = (1.0 - smoothstep(0.7 * far, far, away)) * smoothstep(0.5, 1.6, away) * fade.w, near = 1.0 - smoothstep(0.2 * eye.w, 0.9 * eye.w, away);\n"
    "    float stays = 1.0 - smoothstep(0.68 * own.y, 0.97 * own.y, away), t = corner.y, c = cos(more.y * 6.2832), s = sin(more.y * 6.2832);\n"
    "    if (keep * stays <= 0.0 || dot(vec4(at, 1.0), vec4(matrix[0].w, matrix[1].w, matrix[2].w, matrix[3].w)) < -1.0) {\n"
    "        gl_Position = vec4(2.0, 2.0, 0.0, 1.0);\n"
    "        lit = shaded = sun_at = vec3(0.0);\n"
    "        on = vec4(0.0);\n"
    "        fog_amount = 0.0;\n"
    "        return;\n"
    "    }\n"
    "    vec3 normal = upright(), press = trodden(at);\n"
    "    vec2 off = mat2(c, s, -s, c) * corner.zw * touched.y, lean = mat2(c, s, -s, c) * form.xy;\n"
    "    vec3 root = at + vec3(off.x, -dot(normal.xz, off) / normal.y, off.y), blows = wind(root.xz);\n"
    /* Higher and lower places, warmer and cooler ones. */
    "    float grown = 0.5 + 0.5 * sin(root.x * 0.9 + 1.3 * sin(root.z * 0.55)) * sin(root.z * 0.8 + 1.1 * sin(root.x * 0.4));\n"
    "    float warm = 0.5 + 0.5 * sin(root.x * 0.31 + 1.9 * sin(root.z * 0.23) + 0.8 * sin(root.z * 0.9)) * sin(root.z * 0.27 + 1.4 * sin(root.x * 0.19));\n"
    "    float inside = smoothstep(0.08, 0.8, much + 0.2 * (hash(at.xz) - 0.4));\n"
    "    float high = 0.40 * form.z * inside * keep * stays * (0.80 + 0.40 * grown) * (1.0 - press.z);\n"
    /* Neighbours lie the same way, as if combed. */
    "    float combed = 2.2 * sin(root.x * 0.37 + 1.1 * sin(root.z * 0.29)) + 1.7 * sin(root.z * 0.43 + 1.2 * sin(root.x * 0.21));\n"
    "    vec2 bend = lean * form.w + 0.38 * vec2(cos(combed), sin(combed)) + blows.xy * (0.7 + 0.3 * form.z) + press.xy * 1.2;\n"
    "    vec3 up = normalize(mix(vec3(0.0, 1.0, 0.0), normal, 0.45));\n"
    "    vec3 world = root + up * high * (t - 0.22 * min(dot(bend, bend), 2.5) * t * t) + vec3(bend.x, 0.0, bend.y) * high * t * t;\n"
    /* Half turned to whoever looks, so that none is only a line. */
    "    vec2 view = normalize(root.xz - eye.xz), flat_ = vec2(-lean.y, lean.x), across = vec2(-view.y, view.x);\n"
    "    across = normalize(mix(flat_, across * (dot(flat_, across) < 0.0 ? -1.0 : 1.0), 0.55));\n"
    "    float width = 0.022 * (1.0 + away * 0.052) * (0.62 + 0.95 * t - 1.57 * t * t) * sqrt(max(keep * stays, 0.0)) * smoothstep(0.0, 0.3, inside);\n"
    "    world.xz += across * corner.x * width;\n"
    "    shine();\n"
    /* Dark and cool at the ground, light at the tips, lighter still where a gust lays them over. On the mean as bright as the land. */
    "    float tall = smoothstep(0.0, 1.0, t), glows = pow(max(dot(vec3(view.x, 0.0, view.y), -sun.xyz), 0.0), 2.0) * known.x * state.y;\n"
    "    vec3 tone = mix(vec3(0.60, 0.72, 0.58), vec3(1.07, 1.08, 0.96), tall) * mix(vec3(0.93, 1.0, 0.98), vec3(1.07, 1.01, 0.88), warm);\n"
    "    tone *= (0.92 + 0.16 * own.x) * (0.93 + 0.12 * grown) * (1.0 + tall * (0.17 * blows.z + 0.16 * glows));\n"
    "    on = vec4(mix(vec3(1.0), tone, near * smoothstep(0.0, 0.6, much)), corner.x * near);\n"
    "    place(world);\n"
    "}\n";

static const char *const pixel_text =
    "layout(location = 0) in vec3 lit;\nlayout(location = 1) in vec3 shaded;\n"
    "layout(location = 3) in vec4 on;\nlayout(location = 4) in float fog_amount;\n"
    "layout(location = 0) out vec4 result;\n"
    "layout(std140, set = 3, binding = 0) uniform Draw { vec4 fog_color; };\n"
    /* What would be brighter than the picture can show keeps its colour. */
    "vec3 within(vec3 c) { float most = max(c.r, max(c.g, c.b)); return most > 0.8 ? c * (0.8 + 0.2 * (1.0 - exp((0.8 - most) / 0.2))) / most : c; }\n"
    /* One side of a blade is a little lighter, as if it were round. */
    "void main() {\n"
    "    vec3 own = mix(lit, shaded, covers()) * on.rgb * (1.0 + 0.09 * on.w);\n"
    "    result = vec4(mix(fog_color.rgb, within(own), fog_amount), 1.0);\n"
    "}\n";

static SDL_GPUShader *make_vertex_shader(void)
{
    SDL_GPUShader *shader;
    Text text = { 0 };

    text_add(&text, "#version 450\n#define TOUCHES %d\n#define LAMPS %d\n%s", TOUCHES, LAMPS, vertex_text);
    shader = shader_compile(device, SDL_GPU_SHADERSTAGE_VERTEX, text.start, 0, 2);
    text_free(&text);
    return shader;
}

static SDL_GPUShader *make_pixel_shader(bool figures)
{
    SDL_GPUShader *shader;
    Text text = { 0 };

    text_add(&text, "#version 450\nlayout(location = 2) in vec3 sun_at;\n");
    if (figures) {
        text_add(&text, "layout(set = 2, binding = 0) uniform sampler2D sun_figures;\n");
        pixel_shader_write_figures(&text);
    }
    text_add(&text, "float covers() { return %s; }\n%s", figures ? "figure_covers()" : "0.0", pixel_text);
    shader = shader_compile(device, SDL_GPU_SHADERSTAGE_FRAGMENT, text.start, figures, 1 + (uint32_t)figures);
    text_free(&text);
    return shader;
}

static SDL_GPUGraphicsPipeline *make_pipeline(SDL_GPUShader *vertex, SDL_GPUShader *pixel, SDL_GPUSampleCount samples)
{
    const SDL_GPUVertexBufferDescription buffers[2] = { { 0, sizeof(MeadowPoint), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0 }, { 1, sizeof(Corner), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0 } };
    const SDL_GPUVertexAttribute attributes[9] = {
        { 0, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 0 },
        { 1, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Corner, sine) },
        { 7, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Corner, shade) },
        { 2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(MeadowPoint, at) },
        { 3, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(MeadowPoint, color) },
        { 4, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(MeadowPoint, sun) },
        { 5, 0, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, offsetof(MeadowPoint, normal) },
        { 6, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE2_NORM, offsetof(MeadowPoint, open) },
        { 8, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(MeadowPoint, healed) }
    };
    const SDL_GPUColorTargetDescription color = {
        .format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
        .blend_state = { .enable_color_write_mask = true, .color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B }
    };
    const SDL_GPUGraphicsPipelineCreateInfo info = {
        .vertex_shader = vertex, .fragment_shader = pixel, .vertex_input_state = { buffers, 2, attributes, SDL_arraysize(attributes) },
        .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, .multisample_state = { .sample_count = samples },
        .depth_stencil_state = { .enable_depth_test = true, .enable_depth_write = true, .compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL },
        .target_info = { &color, 1, surfaces_depth_format(), true, 0, 0, 0 }
    };
    SDL_GPUGraphicsPipeline *pipeline = vertex && pixel ? SDL_CreateGPUGraphicsPipeline(device, &info) : NULL;

    if (!pipeline)
        fprintf(stderr, "[GRASS] pipeline: %s\n", SDL_GetError());
    return pipeline;
}

/* ---- what lies on the card ---- */

static SDL_GPUBuffer *upload(SDL_GPUBufferUsageFlags usage, const void *data, uint32_t size)
{
    const SDL_GPUBufferCreateInfo info = { usage, size, 0 };
    const SDL_GPUTransferBufferCreateInfo room = { SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, size, 0 };
    SDL_GPUBuffer *buffer = size ? SDL_CreateGPUBuffer(device, &info) : NULL;
    SDL_GPUTransferBuffer *transfer = buffer ? SDL_CreateGPUTransferBuffer(device, &room) : NULL;
    void *memory = transfer ? SDL_MapGPUTransferBuffer(device, transfer, false) : NULL;
    SDL_GPUCommandBuffer *commands = memory ? SDL_AcquireGPUCommandBuffer(device) : NULL;

    if (commands) {
        SDL_GPUCopyPass *copy;

        memcpy(memory, data, size);
        SDL_UnmapGPUTransferBuffer(device, transfer);
        copy = SDL_BeginGPUCopyPass(commands);
        SDL_UploadToGPUBuffer(copy, &(SDL_GPUTransferBufferLocation){ transfer, 0 }, &(SDL_GPUBufferRegion){ buffer, 0, size }, false);
        SDL_EndGPUCopyPass(copy);
        SDL_SubmitGPUCommandBuffer(commands);
    }
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    return buffer;
}

static float chance(int number, int which)
{
    uint32_t h = (uint32_t)number * 0x9E3779B1u ^ (uint32_t)which * 0x85EBCA77u;

    h = (h ^ h >> 15) * 0x2C1B3C6Du;
    h ^= h >> 13;
    return (float)(h & 0xFFFFFF) / 16777216.0f;
}

/* Every shape has the first blades of the one before, with fewer corners each. */
static Shape make_shape(int which)
{
    static const int blades[SHAPES] = { 17, 10, 6 }, segments[SHAPES] = { 3, 2, 1 };
    enum { MOST = 20 * 8 };
    Corner corners[MOST];
    uint16_t indices[MOST * 3];
    uint32_t corner_count = 0, index_count = 0;

    for (int i = 0; i < blades[which]; i++) {
        const float angle = 6.2832f * chance(i, 1), radius = 0.27f * sqrtf(chance(i, 4)), away = 6.2832f * 0.618f * (float)i;
        const float high = 0.70f + 0.50f * chance(i, 2), lean = 0.18f + 0.55f * chance(i, 3);
        int last = 0;

        while (last + 1 < SHAPES && i < blades[last + 1])
            last++;
        for (int k = 0; k <= segments[which]; k++) {
            const float t = powf((float)k / (float)segments[which], 0.8f);
            const bool tip = k == segments[which];

            for (int side = -1; side <= 1 - 2 * tip; side += 2)
                corners[corner_count++] = (Corner){ tip ? 0 : (float)side, t, radius * cosf(away), radius * sinf(away), sinf(angle), cosf(angle), high, lean, chance(i, 5), shape_ends[last] };
            for (int c = 0; k && c < (tip ? 3 : 6); c++) {
                static const int8_t square[6] = { -4, -3, -2, -2, -3, -1 }, point[3] = { -3, -2, -1 };

                indices[index_count++] = (uint16_t)((int)corner_count + (tip ? point[c] : square[c]));
            }
        }
    }
    return (Shape){ upload(SDL_GPU_BUFFERUSAGE_VERTEX, corners, corner_count * sizeof *corners), upload(SDL_GPU_BUFFERUSAGE_INDEX, indices, index_count * sizeof *indices), index_count };
}

static int SDLCALL make_all(void *data)
{
    static SDL_GPUShader *vertex, *pixels[2];
    const SDL_GPUSampleCount samples = (SDL_GPUSampleCount)(intptr_t)data;

    if (!vertex) {
        vertex = make_vertex_shader();
        for (int i = 0; i < 2; i++)
            pixels[i] = make_pixel_shader(i != 0);
        for (int i = 0; i < SHAPES; i++)
            shapes[i] = make_shape(i);
    }
    for (int i = 0; i < 2; i++)
        pipelines[samples][i] = make_pipeline(vertex, pixels[i], samples);
    SDL_SetAtomicInt(&made[samples], 1);
    SDL_SetAtomicInt(&making, 0);
    return 0;
}

/* Until it is there nothing grows, but nothing waits for it either. */
static bool is_made(SDL_GPUSampleCount samples)
{
    SDL_Thread *thread;

    if (SDL_GetAtomicInt(&made[samples]))
        return pipelines[samples][0] && pipelines[samples][1] && shapes[FAR].indices;
    if (SDL_CompareAndSwapAtomicInt(&making, 0, 1)) {
        thread = SDL_CreateThread(make_all, "grass", (void *)(intptr_t)samples);
        if (thread)
            SDL_DetachThread(thread);
        else
            make_all((void *)(intptr_t)samples);
    }
    return false;
}

GrassLevel *grass_make(const Meadow *meadow)
{
    GrassLevel *level = device && meadow && meadow->point_count ? SDL_calloc(1, sizeof *level) : NULL;

    if (!level)
        return NULL;
    level->parts = SDL_malloc(meadow->part_count * sizeof *level->parts);
    level->points = level->parts ? upload(SDL_GPU_BUFFERUSAGE_VERTEX, meadow->points, meadow->point_count * (uint32_t)sizeof *meadow->points) : NULL;
    if (level->parts)
        memcpy(level->parts, meadow->parts, meadow->part_count * sizeof *level->parts);
    if (level->points)
        level->part_count = meadow->part_count;
    return level;
}

void grass_free(GrassLevel *level)
{
    if (!level)
        return;
    SDL_ReleaseGPUBuffer(device, level->points);
    SDL_free(level->parts);
    SDL_free(level);
}

void grass_show(int slot, GrassLevel *level)
{
    if (!device)
        return;
    SDL_LockMutex(lock);
    grass_free(next[slot].level);
    next[slot].level = level;
    next[slot].changed = true;
    SDL_UnlockMutex(lock);
}

void grass_start(SDL_GPUDevice *gpu)
{
    lock = SDL_CreateMutex();
    device = gpu;
    sampler = SDL_CreateGPUSampler(gpu, &(SDL_GPUSamplerCreateInfo){ .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
                                                                    .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE });
}

void grass_set(int wanted, SDL_GPUSampleCount samples)
{
    strength = wanted;
    if (strength && device)
        is_made(samples);
}

bool grass_is_made(SDL_GPUSampleCount samples)
{
    return is_made(samples);
}

bool grass_on(void)
{
    return strength != 0;
}

void grass_next_frame(void)
{
    SDL_LockMutex(lock);
    for (int i = 0; i < SUN_LEVELS; i++)
        if (next[i].changed) {
            grass_free(shown[i]);
            shown[i] = next[i].level;
            next[i].level = NULL;
            next[i].changed = false;
        }
    SDL_UnlockMutex(lock);
}

void grass_spares(const float at[3])
{
    int free = -1;

    SDL_LockSpinlock(&steps_lock);
    for (int i = 0; i < SPARED; i++) {
        if (spared[i].seen <= 0 && !spared[i].here) {
            free = free < 0 ? i : free;
        } else if (fabsf(spared[i].at[0] - at[0]) + fabsf(spared[i].at[1] - at[1]) + fabsf(spared[i].at[2] - at[2]) < 0.3f) {
            memcpy(spared[i].at, at, sizeof spared[i].at);
            spared[i].here = true;
            free = -1;
            break;
        }
        if (i == SPARED - 1 && free >= 0) {
            memcpy(spared[free].at, at, sizeof spared[free].at);
            spared[free].here = true;
        }
    }
    SDL_UnlockSpinlock(&steps_lock);
}

void grass_frame(const float at[3], float seconds)
{
    const float apart = 0.45f, lasts = 2.4f, round = 200 * 3.14159265f;
    float way[2], length;

    SDL_LockSpinlock(&steps_lock);
    blown = fmod(blown + seconds, round);
    for (int i = 0; i < step_count; i++)
        steps[i].age += seconds / lasts;
    while (step_count > 1 && steps[step_count - 1].age >= 1)
        step_count--;
    for (int i = 0; i < SPARED; i++) {
        spared[i].seen = SDL_clamp(spared[i].seen + (spared[i].here ? 4 : -2) * seconds, 0.0f, 1.0f);
        spared[i].here = spared[i].here && seconds <= 0;
    }
    if (at) {
        /* The first one goes along, the others stay where it was. */
        if (!step_count) {
            memset(&steps[0], 0, sizeof steps[0]);
            memcpy(steps[0].at, at, sizeof steps[0].at);
            step_count = 1;
        }
        way[0] = at[0] - steps[SDL_min(1, step_count - 1)].at[0];
        way[1] = at[2] - steps[SDL_min(1, step_count - 1)].at[2];
        length = hypotf(way[0], way[1]);
        if (length > apart) {
            memmove(steps + 1, steps, sizeof steps - sizeof *steps);
            step_count = SDL_min(step_count + 1, STEPS);
            memcpy(steps[1].at, at, sizeof steps[1].at);
            for (int k = 0; k < 2; k++)
                steps[0].way[k] = steps[1].way[k] = way[k] / length;
            steps[1].age = 0;
        }
        memcpy(steps[0].at, at, sizeof steps[0].at);
        steps[0].age = 0;
    }
    SDL_UnlockSpinlock(&steps_lock);
}

/* ---- drawing ---- */

/* As the shader puts it on the screen, before the division by the fourth number. */
static bool is_seen(const GrassVertex *u, const MeadowPart *part)
{
    int outside[5] = { 0 };

    for (int i = 0; i < 8; i++) {
        const float at[4] = { i & 1 ? part->high[0] + 1 : part->low[0] - 1, i & 2 ? part->high[1] + 1 : part->low[1] - 0.5f, i & 4 ? part->high[2] + 1 : part->low[2] - 1, 1 };
        float p[4] = { 0 }, x, y;

        for (int k = 0; k < 4; k++)
            for (int row = 0; row < 4; row++)
                p[k] += u->matrix[row][k] * at[row];
        x = (p[0] * u->scale[0] + u->offset[0] * p[3]) * u->screen[0] - p[3];
        x = x * u->wide[0] + u->wide[1] * p[3];
        y = p[3] - (p[1] * u->scale[1] + u->offset[1] * p[3]) * u->screen[1];
        outside[0] += x < -p[3];
        outside[1] += x > p[3];
        outside[2] += y < -p[3];
        outside[3] += y > p[3];
        outside[4] += p[3] <= 0;
    }
    for (int i = 0; i < 5; i++)
        if (outside[i] == 8)
            return false;
    return true;
}

static float nearest(const MeadowPart *part, const float eye[4])
{
    float sum = 0;

    for (int k = 0; k < 3; k++) {
        const float off = SDL_max(SDL_max(part->low[k] - eye[k], eye[k] - part->high[k]), 0.0f);

        sum += off * off;
    }
    return sqrtf(sum);
}

/* For tests: HT_GRASS=20000:0,21000:2 changes its strength from so many milliseconds on. */
static int wanted_strength(void)
{
    static const char *left;
    static int is = -1;
    static bool looked;
    char *end;

    if (!looked) {
        left = getenv("HT_GRASS");
        looked = true;
    }
    while (left && SDL_GetTicks() >= strtoul(left, &end, 10)) {
        is = (int)strtol(end + 1, &end, 10);
        left = *end == ',' ? end + 1 : NULL;
    }
    return is < 0 ? strength : is;
}

static void fill(GrassVertex *to, const float (*c)[4], const VertexUniforms *vertex, int slot)
{
    const SunVertex *sun = sunlight_vertex();
    const SunPixel *pixel = sunlight_pixel_of(slot);

    memset(to, 0, sizeof *to);
    memcpy(to->matrix, c[96], sizeof to->matrix);
    memcpy(to->scale, c[96 - 38], sizeof to->scale);
    memcpy(to->offset, c[96 - 37], sizeof to->offset);
    memcpy(to->screen, vertex->screen, sizeof to->screen);
    memcpy(to->wide, vertex->wide, sizeof to->wide);
    memcpy(to->fog, vertex->fog, sizeof to->fog);
    to->fade[0] = c[96 + 13][0];
    to->fade[1] = c[96 + 13][1];
    to->fade[3] = 1;
    for (int k = 0; k < 3; k++)
        to->eye[k] = sun->place[k][3];
    memcpy(to->light, pixel->light, sizeof to->light);
    memcpy(to->shade, pixel->shade, sizeof to->shade);
    memcpy(to->sun, pixel->direction, sizeof to->sun);
    memcpy(to->tint, c[96 + 11], sizeof to->tint);
    to->state[0] = sunlight_painted(slot);
    to->state[1] = sunlight_shines_in(slot);
    to->state[3] = lamps_on();
    SDL_LockSpinlock(&steps_lock);
    to->fade[2] = (float)blown;
    SDL_UnlockSpinlock(&steps_lock);
}

typedef struct { float at[4], way[4]; } Touch;

/* All of them, those of the figure first. */
static int find_touches(Touch out[STEPS + SPARED])
{
    int count = 0;

    SDL_LockSpinlock(&steps_lock);
    for (int i = 0; i < step_count; i++) {
        const float left = 1 - steps[i].age;

        out[count++] = (Touch){ { steps[i].at[0], steps[i].at[1], steps[i].at[2], left * left * (3 - 2 * left) }, { steps[i].way[0], steps[i].way[1], 0.95f, 0.68f } };
    }
    for (int i = 0; i < SPARED; i++)
        if (spared[i].seen > 0)
            out[count++] = (Touch){ { spared[i].at[0], spared[i].at[1], spared[i].at[2], spared[i].seen }, { 0, 0, 1.3f, 0.85f } };
    SDL_UnlockSpinlock(&steps_lock);
    return count;
}

/* Those that reach into a part. */
static int touches_of(const MeadowPart *part, const Touch *all, int count, GrassVertex *to)
{
    const float around = 1.6f;
    int found = 0;

    for (int i = 0; i < count && found < TOUCHES; i++) {
        const float *at = all[i].at;

        if (at[0] < part->low[0] - around || at[0] > part->high[0] + around || at[2] < part->low[2] - around || at[2] > part->high[2] + around)
            continue;
        memcpy(to->touches[found], all[i].at, sizeof all[i].at);
        memcpy(to->ways[found++], all[i].way, sizeof all[i].way);
    }
    return found;
}

typedef struct { const MeadowPart *part; float away; } Seen;

static int SDLCALL by_distance(const void *a, const void *b)
{
    const float first = ((const Seen *)a)->away, second = ((const Seen *)b)->away;

    return (first > second) - (first < second);
}

static uint32_t draw_level(const GrassLevel *level, int slot, GrassVertex *vertex, const GrassPixel *pixel, SDL_GPUSampleCount samples, int much)
{
    enum { MOST = 512 };
    const float farthest = 45, reach = much > 1 ? 70.0f : 50.0f, close = much > 1 ? 13.0f : 9.0f, share = much > 1 ? 1.0f : 0.65f;
    const int figures = sunlight_shines_in(slot) && sunlight_pixel_of(slot)->figures[0] > 0;
    Seen seen[MOST];
    int count = 0;
    uint32_t triangles = 0;
    int sent = 1;
    Touch touches[STEPS + SPARED];
    const int touch_count = find_touches(touches);

    vertex->eye[3] = reach;
    vertex->state[2] = close;
    /* Fewer of them stand farther apart. */
    vertex->touched[1] = much > 1 ? 1.0f : 1.45f;
    for (uint32_t i = 0; i < level->part_count && count < MOST; i++) {
        const MeadowPart *part = &level->parts[i];
        const float away = part->count ? nearest(part, vertex->eye) : reach;

        if (away < reach && is_seen(vertex, part))
            seen[count++] = (Seen){ part, away };
    }
    if (!count)
        return 0;
    /* What is near hides much of what is behind it. */
    SDL_qsort(seen, (size_t)count, sizeof *seen, by_distance);
    pass_pipeline(pipelines[samples][figures], 1);
    pass_vertex_data(1, lamps_pixel(), sizeof(LampPixel));
    pass_pixel_data(0, pixel, sizeof *pixel);
    if (figures) {
        const SDL_GPUTextureSamplerBinding picture = { sunlight_figures_target(), sampler };

        passes_reads(picture.texture);
        pass_pixel_data(1, sunlight_pixel_of(slot), sizeof(SunPixel));
        pass_textures(&picture, 1);
    }
    for (int i = 0; i < count; i++) {
        const MeadowPart *part = seen[i].part;
        const float away = seen[i].away, most = away <= close ? 1.0f : powf((reach - away) / (reach - close), 1 / 0.45f);
        const uint32_t tufts = (uint32_t)((float)part->count * SDL_min(most * 1.02f + 0.01f, 1.0f) * share);
        const Shape *shape = &shapes[away > shape_ends[MIDDLE] ? FAR : away > shape_ends[NEAR] ? MIDDLE : NEAR];
        const int touched = away < farthest ? touches_of(part, touches, touch_count, vertex) : 0;
        const float healed = sunlight_healed(slot, part->heals, part->heal_count);

        if (!tufts)
            continue;
        if (touched || sent || healed != vertex->touched[2]) {
            vertex->touched[0] = (float)touched;
            vertex->touched[2] = healed;
            pass_vertex_data(0, vertex, sizeof *vertex);
            sent = touched;
        }
        pass_draw_own(level->points, part->first * (uint32_t)sizeof(MeadowPoint), shape->corners, shape->indices, false, 0, shape->count, tufts);
        triangles += shape->count / 3 * tufts;
    }
    return triangles;
}

bool grass_draw(const float (*constants)[4], const VertexUniforms *vertex_uniforms, const PixelUniforms *pixel_uniforms, SDL_GPUSampleCount samples)
{
    static uint32_t frames;
    const int much = wanted_strength();
    GrassPixel pixel = { 0 };
    uint32_t triangles = 0;

    if (!much || !is_made(samples))
        return false;
    memcpy(pixel.fog_color, pixel_uniforms->fog_color, sizeof pixel.fog_color);
    for (int slot = 0; slot < SUN_LEVELS; slot++) {
        GrassVertex vertex;

        if (!shown[slot] || !shown[slot]->part_count)
            continue;
        fill(&vertex, constants, vertex_uniforms, slot);
        triangles += draw_level(shown[slot], slot, &vertex, &pixel, samples, much);
    }
    if (triangles && ++frames % 600 == 1)
        fprintf(stderr, "[GRASS] %u triangles\n", triangles);
    return triangles != 0;
}
