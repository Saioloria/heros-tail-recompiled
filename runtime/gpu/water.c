#include "water.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "commands.h"
#include "sunlight.h"
#include "surfaces.h"

enum { RINGS = 12, WAVES = 512 };

/* The block "Water", in std140 layout. */
typedef struct {
    float eye[4];               /* and how much of the mirror counts */
    float screen[4];            /* 1 / width and height in pixels, and what the fog goes by */
    float fog[4];               /* as in VertexUniforms */
    float level[4];             /* how high the water is that the mirror shows */
    float drift[2][4];          /* how far each of three layers of waves has moved, and the net of light */
    float shore[4];             /* where its texels begin, and 1 / how far they go */
    float sun[4];               /* where it stands, and how bright it is */
    float state[4];             /* the time, how many rings, and whether the draw is blended */
    float rings[RINGS][4];      /* x, z, how old from 0 to 1, how strong */
} WaterPixel;

struct WaterLevel {
    SDL_GPUTexture *shore;
    float place[4];
    LandWater *pictures;
    uint32_t count;
};

/* The block "Shine", in std140 layout. */
typedef struct {
    float eye[4];               /* and how much of the mirror counts */
    float screen[4];            /* 1 / width and height in pixels, how high the mirror lies, whether the draw is blended */
    float empty[4];             /* the colour where there is no mirror */
    float drift[2][4];
    float look[4], more[4];     /* see `shines` */
} ShinePixel;

/* How high its waves are, how blurred the mirror image is, how much of it is seen from above and how much along the surface; how far it takes on
 * the colour of what lies below, and how bright the light on it is. Ice stands still. */
static const struct { float look[4], more[4]; } shines[] = {
    [WATER_SWAMP] = { { 0.45f, 0.0040f, 0.07f, 0.82f }, { 0.45f, 0.05f } },
    [WATER_POOL] = { { 0.22f, 0.0025f, 0.06f, 0.80f }, { 0.25f, 0.06f } },
    [WATER_BROOK] = { { 0.70f, 0.0040f, 0.04f, 0.60f }, { 0.35f, 0.10f } },
    [WATER_ICE] = { { 0.00f, 0.0110f, 0.17f, 0.74f }, { 0.25f, 0.06f } }
};

static SDL_GPUDevice *device;
static SDL_Mutex *lock;
static struct { WaterLevel *level; bool changed; } next[SUN_LEVELS];
static WaterLevel *shown[SUN_LEVELS];
static SDL_AtomicInt files[SUN_LEVELS];
static SDL_GPUTexture *waves, *nets, *nothing;          /* the first two only once there is water to draw */
static SDL_AtomicInt made;
static SDL_GPUSampler *repeats, *clamps;
static int strength, way;

static SDL_SpinLock figure_lock;
static struct { float at[2], age, strong; } rings[RINGS];
/* The first time begins again after 200 pi, which none of the sines it is for notices. */
static struct { float at[3]; bool there; double time, whole; float moved, waited; } figure;

static struct {
    SDL_GPUTexture *samples, *depth, *picture;
    uint32_t width, height;
    SDL_GPUSampleCount count;
    float height_now, height_next, away_next;   /* what it is level with in this frame, and in the next one */
    bool now, next, sent;
    Uint64 since;
} mirror;

static WaterPixel pixel;
static ShinePixel shine;
static struct { float at[8]; int count; } heights;      /* of the water in this frame */

/* ---- pictures ---- */

static SDL_GPUTexture *upload(SDL_GPUTextureFormat format, uint32_t each, uint32_t width, uint32_t height, const void *pixels, bool smaller)
{
    uint32_t levels = 1;
    const uint32_t size = each * width * height;

    while (smaller && SDL_max(width, height) >> levels)
        levels++;
    const SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | (smaller ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET : 0),
        .width = width, .height = height, .layer_count_or_depth = 1, .num_levels = levels
    };
    const SDL_GPUTransferBufferCreateInfo room = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = size };
    SDL_GPUTexture *texture = SDL_CreateGPUTexture(device, &info);
    SDL_GPUTransferBuffer *transfer = texture ? SDL_CreateGPUTransferBuffer(device, &room) : NULL;
    void *memory = transfer ? SDL_MapGPUTransferBuffer(device, transfer, false) : NULL;
    SDL_GPUCommandBuffer *commands = memory ? SDL_AcquireGPUCommandBuffer(device) : NULL;

    if (commands) {
        SDL_GPUCopyPass *copy;

        memcpy(memory, pixels, size);
        SDL_UnmapGPUTransferBuffer(device, transfer);
        copy = SDL_BeginGPUCopyPass(commands);
        SDL_UploadToGPUTexture(copy, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = transfer, .pixels_per_row = width, .rows_per_layer = height },
                               &(SDL_GPUTextureRegion){ .texture = texture, .w = width, .h = height, .d = 1 }, false);
        SDL_EndGPUCopyPass(copy);
        if (smaller)
            SDL_GenerateMipmapsForGPUTexture(commands, texture);
        SDL_SubmitGPUCommandBuffer(commands);
    } else {
        fprintf(stderr, "[WATER] no room on the card for %u x %u: %s\n", width, height, SDL_GetError());
        SDL_ReleaseGPUTexture(device, texture);
        texture = NULL;
    }
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    return texture;
}

static float chance(uint32_t number)
{
    number = (number ^ 61) ^ number >> 16;
    number *= 9;
    number ^= number >> 4;
    number *= 0x27D4EB2D;
    number ^= number >> 15;
    return (float)(number & 0xFFFFFF) / 16777216.0f;
}

static uint16_t half(float value)
{
    const float size = fabsf(value);
    int exponent;
    const float part = frexpf(size, &exponent);

    if (size < 6.2e-5f)
        return 0;
    return (uint16_t)((value < 0 ? 0x8000 : 0) | (exponent + 14) << 10 | ((uint32_t)(part * 2048) & 0x3FF));
}

/* Waves that go on without an edge: how the surface leans along x and z, and how high it is. Most run about the same way, and their crests are
 * narrower than what lies between them. */
static SDL_GPUTexture *make_waves(void)
{
    enum { SINES = 72 };
    static float table[WAVES][2];
    static struct { int x, z, phase; float high; } sines[SINES];
    float (*all)[3] = SDL_calloc(WAVES * WAVES, sizeof *all);
    uint16_t (*texels)[4] = SDL_malloc(WAVES * WAVES * sizeof *texels);
    double square = 0, middle = 0, tall = 0;
    SDL_GPUTexture *texture = NULL;

    for (int i = 0; i < WAVES; i++) {
        const float at = 6.2831853f * (float)i / WAVES, sharp = 1.2f, crest = expf(sharp * (sinf(at) - 1));

        table[i][0] = crest;
        table[i][1] = sharp * cosf(at) * crest;
    }
    for (uint32_t i = 0; i < SINES; i++) {
        const float many = 2.0f * powf(19.0f, (float)i / SINES), spread = 2 * chance(97 * i + 13) - 1;
        const float angle = 0.6f + (1.3f + 1.8f * (float)i / SINES) * spread;

        sines[i].x = (int)roundf(cosf(angle) * many);
        sines[i].z = (int)roundf(sinf(angle) * many);
        sines[i].phase = (int)(chance(53 * i + 7) * WAVES);
        sines[i].high = powf(hypotf((float)sines[i].x, (float)sines[i].z), -1.45f);
    }
    for (int i = 0; all && texels && i < WAVES * WAVES; i++) {
        for (int s = 0; s < SINES; s++) {
            const float *at = table[(sines[s].x * (i % WAVES) + sines[s].z * (i / WAVES) + sines[s].phase) & (WAVES - 1)];

            all[i][0] += at[1] * (float)sines[s].x * sines[s].high;
            all[i][1] += at[1] * (float)sines[s].z * sines[s].high;
            all[i][2] += at[0] * sines[s].high;
        }
        square += all[i][0] * all[i][0] + all[i][1] * all[i][1];
        middle += all[i][2];
        tall += all[i][2] * all[i][2];
    }
    if (all && texels) {
        const float slope = 1 / (float)sqrt(square / (WAVES * WAVES)), mean = (float)(middle / (WAVES * WAVES));
        const float height = 1 / (float)sqrt(tall / (WAVES * WAVES) - mean * mean);

        for (int i = 0; i < WAVES * WAVES; i++) {
            const uint16_t texel[4] = { half(all[i][0] * slope), half(all[i][1] * slope), half((all[i][2] - mean) * height), 0 };

            memcpy(texels[i], texel, sizeof texel);
        }
        texture = upload(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, 8, WAVES, WAVES, texels, true);
    }
    SDL_free(texels);
    SDL_free(all);
    return texture;
}

/* How much farther the second nearest of some points is than the nearest, which is 0 along a net between them. `cells` of them to a side. */
static float net_at(float x, float z, int cells, uint32_t seed)
{
    const int column = (int)floorf(x * (float)cells), row = (int)floorf(z * (float)cells);
    float first = 9, second = 9;

    for (int i = 0; i < 9; i++) {
        const int c = column + i % 3 - 1, r = row + i / 3 - 1;
        const uint32_t name = (uint32_t)((r + cells) % cells * cells + (c + cells) % cells) + seed;
        const float away = hypotf((float)c + chance(2 * name + 1) - x * (float)cells, (float)r + chance(2 * name + 7919) - z * (float)cells);

        if (away < first) {
            second = first;
            first = away;
        } else {
            second = SDL_min(second, away);
        }
    }
    return second - first;
}

/* Nets that go on without an edge: large and small bubbles of foam, the light that waves gather on the ground, and even noise. */
static SDL_GPUTexture *make_nets(void)
{
    uint8_t (*texels)[4] = SDL_malloc(WAVES * WAVES * sizeof *texels);
    SDL_GPUTexture *texture;

    if (!texels)
        return NULL;
    for (int i = 0; i < WAVES * WAVES; i++) {
        const float x = (float)(i % WAVES) / WAVES, z = (float)(i / WAVES) / WAVES, round = 6.2831853f;
        /* Bent, or the net would be made of straight lines. */
        const float bent_x = x + 0.016f * sinf(round * (3 * z + 1.3f * sinf(round * x))) + 0.007f * sinf(round * (7 * z + 5 * x));
        const float bent_z = z + 0.016f * sinf(round * (3 * x + 1.1f * sinf(round * z))) + 0.007f * sinf(round * (8 * x - 5 * z));
        const float light = SDL_max(1 - net_at(bent_x, bent_z, 7, 40000) * 1.25f, 0.0f);
        const float noise = 0.5f + 0.25f * sinf(round * (2 * x + z + 0.7f * sinf(round * (z - x)))) + 0.25f * sinf(round * (3 * z - 2 * x + 0.8f * sinf(round * 2 * x)));

        texels[i][0] = (uint8_t)(255 * SDL_clamp(1 - net_at(bent_x, bent_z, 11, 0) * 1.1f, 0.0f, 1.0f));
        texels[i][1] = (uint8_t)(255 * SDL_clamp(1 - net_at(x + bent_x * 0.5f, z + bent_z * 0.5f, 26, 10000) * 1.1f, 0.0f, 1.0f));
        texels[i][2] = (uint8_t)(255 * light * light * light);
        texels[i][3] = (uint8_t)(255 * SDL_clamp(noise, 0.0f, 1.0f));
    }
    texture = upload(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, WAVES, WAVES, texels, true);
    SDL_free(texels);
    return texture;
}

/* ---- what lies on the card ---- */

WaterLevel *water_make(const Shore *shore, const LandWater *pictures, uint32_t count)
{
    WaterLevel *level = device && count ? SDL_calloc(1, sizeof *level) : NULL;

    if (level && !SDL_GetAtomicInt(&made)) {
        waves = make_waves();
        nets = make_nets();
        SDL_SetAtomicInt(&made, 1);
    }
    if (!level)
        return NULL;
    level->pictures = SDL_malloc(count * sizeof *pictures);
    if (!level->pictures) {
        SDL_free(level);
        return NULL;
    }
    memcpy(level->pictures, pictures, count * sizeof *pictures);
    level->count = count;
    if (shore) {
        level->shore = upload(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, shore->width, shore->height, shore->texels, false);
        memcpy(level->place, (const float[4]){ shore->x, shore->z, 1 / (shore->texel * (float)shore->width), 1 / (shore->texel * (float)shore->height) }, sizeof level->place);
    }
    return level;
}

static void forget(WaterLevel *level, bool was_drawn)
{
    if (!level)
        return;
    if (was_drawn)
        commands_release(level->shore);
    else
        SDL_ReleaseGPUTexture(device, level->shore);
    SDL_free(level->pictures);
    SDL_free(level);
}

void water_free(WaterLevel *level)
{
    forget(level, false);
}

void water_show(int slot, WaterLevel *level)
{
    if (!device)
        return;
    SDL_LockMutex(lock);
    forget(next[slot].level, false);
    next[slot].level = level;
    next[slot].changed = true;
    SDL_SetAtomicInt(&files[slot], 0);
    SDL_UnlockMutex(lock);
}

void water_place(int slot, uint32_t file)
{
    SDL_SetAtomicInt(&files[slot], (int)(file & 0x7FFFFFFF));
}

void water_start(SDL_GPUDevice *gpu)
{
    const SDL_GPUSamplerCreateInfo again = { .min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR, .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
                                             .max_lod = 16, .enable_anisotropy = true, .max_anisotropy = 4 };
    const SDL_GPUSamplerCreateInfo once = { .min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR,
                                            .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE };

    device = gpu;
    lock = SDL_CreateMutex();
    repeats = SDL_CreateGPUSampler(gpu, &again);
    clamps = SDL_CreateGPUSampler(gpu, &once);
    nothing = upload(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, 1, 1, (const uint8_t[4]){ 255, 255, 255, 255 }, false);
}

void water_set(int wanted)
{
    strength = wanted;
}

/* For tests: HT_WATER=20000:0,21000:2 changes its strength from so many milliseconds on. */
static int wanted_strength(void)
{
    static const char *left;
    static int is = -1;
    static bool looked;
    char *end;

    if (!looked) {
        left = getenv("HT_WATER");
        looked = true;
    }
    while (left && SDL_GetTicks() >= strtoul(left, &end, 10)) {
        is = (int)strtol(end + 1, &end, 10);
        left = *end == ',' ? end + 1 : NULL;
    }
    return !strength || is < 0 ? strength : is;
}

/* ---- the figure ---- */

static void add_ring(float x, float z, float strong)
{
    int oldest = 0;

    for (int i = 0; i < RINGS; i++)
        if (rings[i].age > rings[oldest].age)
            oldest = i;
    rings[oldest].at[0] = x;
    rings[oldest].at[1] = z;
    rings[oldest].age = 0;
    rings[oldest].strong = strong;
}

void water_frame(const float at[3], float seconds)
{
    const float lasts = 2.6f, round = 200 * 3.14159265f;

    SDL_LockSpinlock(&figure_lock);
    figure.time = fmod(figure.time + seconds, round);
    figure.whole += seconds;
    for (int i = 0; i < RINGS; i++)
        rings[i].age = SDL_min(rings[i].age + seconds / lasts, 1.0f);
    if (at && figure.there) {
        figure.moved += hypotf(at[0] - figure.at[0], at[2] - figure.at[2]);
        figure.waited += seconds;
        if (figure.moved > 1.1f || figure.waited > 1.1f) {
            add_ring(at[0], at[2], figure.moved > 1.1f ? 1.0f : 0.45f);
            figure.moved = figure.waited = 0;
        }
    }
    figure.there = at != NULL;
    if (at)
        memcpy(figure.at, at, sizeof figure.at);
    SDL_UnlockSpinlock(&figure_lock);
}

/* ---- the mirror ---- */

static SDL_GPUTexture *target(SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage, SDL_GPUSampleCount samples)
{
    const SDL_GPUTextureCreateInfo info = { .type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = usage, .width = mirror.width, .height = mirror.height,
                                            .layer_count_or_depth = 1, .num_levels = 1, .sample_count = samples };

    return SDL_CreateGPUTexture(device, &info);
}

static bool make_mirror(uint32_t width, uint32_t height)
{
    const SDL_GPUSampleCount samples = surfaces_samples();

    if (mirror.picture && mirror.width == width && mirror.height == height && mirror.count == samples)
        return true;
    commands_release(mirror.samples);
    commands_release(mirror.depth);
    commands_release(mirror.picture);
    mirror.width = width;
    mirror.height = height;
    mirror.count = samples;
    mirror.picture = target(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, SDL_GPU_SAMPLECOUNT_1);
    mirror.samples = samples == SDL_GPU_SAMPLECOUNT_1 ? NULL : target(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, samples);
    mirror.depth = target(surfaces_depth_format(), SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, samples);
    return mirror.picture && mirror.depth;
}

bool water_mirrors(bool sky)
{
    return mirror.now && (way > 1 || sky);
}

/* ---- drawing ---- */

void water_next_frame(void)
{
    SDL_LockMutex(lock);
    for (int i = 0; i < SUN_LEVELS; i++)
        if (next[i].changed) {
            forget(shown[i], true);
            shown[i] = next[i].level;
            next[i].level = NULL;
            next[i].changed = false;
        }
    SDL_UnlockMutex(lock);
    way = SDL_GetAtomicInt(&made) && waves && nets ? wanted_strength() : 0;
    if (mirror.next && (!mirror.now || fabsf(mirror.height_next - mirror.height_now) > 0.01f))
        mirror.since = SDL_GetTicks();
    mirror.now = mirror.next && way;
    mirror.height_now = mirror.height_next;
    mirror.next = mirror.sent = false;
    heights.count = 0;
    mirror.away_next = 1e18f;
}

bool water_on(void)
{
    return way != 0;
}

WaterKind water_kind(uint32_t address)
{
    address &= 0x7FFFFFFF;
    for (int slot = 0; way && slot < SUN_LEVELS; slot++) {
        const uint32_t file = (uint32_t)SDL_GetAtomicInt(&files[slot]);

        for (uint32_t i = 0; file && shown[slot] && i < shown[slot]->count; i++)
            if (file + shown[slot]->pictures[i].at == address)
                return shown[slot]->pictures[i].kind;
    }
    return NO_WATER;
}

void water_level_at(float height, float away)
{
    const float above = sunlight_vertex()->place[1][3] - height;

    /* The nearest one below the camera is what the mirror is level with. */
    if (heights.count < (int)SDL_arraysize(heights.at))
        heights.at[heights.count++] = height;
    /* Of two that are as near it stays with the one it has. */
    if (mirror.now && height == mirror.height_now)
        away *= 0.4f;
    if (above > 0 && away < mirror.away_next) {
        mirror.next = true;
        mirror.away_next = away;
        mirror.height_next = height;
    }
}

/* The first one in a frame that shows it asks for the mirror. How much of it is seen by now. */
static float ask_for_mirror(uint32_t height, const float fog_color[4])
{
    /* The waves blur it anyway. */
    enum { HIGHEST = 480 };
    Mirror wanted = { .sky = way < 2 };

    if (!mirror.now)
        return 0;
    if (!mirror.sent) {
        const uint32_t part = SDL_min(height / 2, (uint32_t)HIGHEST);

        memcpy(wanted.empty, fog_color, sizeof wanted.empty);
        if (!sunlight_mirror(mirror.height_now, wanted.matrix) || !make_mirror(part * 4 / 3, part))
            return 0;
        wanted.color = mirror.samples ? mirror.samples : mirror.picture;
        wanted.picture = mirror.picture;
        wanted.depth = mirror.depth;
        wanted.width = mirror.width;
        wanted.height = mirror.height;
        passes_mirror(&wanted);
        mirror.sent = true;
    }
    return SDL_min((float)(SDL_GetTicks() - mirror.since) / 250.0f, 1.0f);
}

static void read_drift(float drift[2][4])
{
    static const float speed[8] = { 0.018f, 0.011f, 0.034f, -0.021f, 0.071f, 0.064f, 0.021f, -0.017f };

    SDL_LockSpinlock(&figure_lock);
    for (int k = 0; k < 8; k++)
        drift[k / 4][k % 4] = (float)fmod(figure.whole * speed[k], 1.0);
    SDL_UnlockSpinlock(&figure_lock);
}

void water_batch(float height, float away, bool blended, const float (*constants)[4], const VertexUniforms *vertex, const float fog_color[4], uint32_t width, uint32_t height_in_pixels)
{
    const SunVertex *sun = sunlight_vertex();
    const SunPixel *day = sunlight_pixel();
    const WaterLevel *level = shown[sunlight_slot()];
    float seen;
    int count = 0;

    water_level_at(height, away);
    seen = fabsf(height - mirror.height_now) < 0.3f ? ask_for_mirror(height_in_pixels, fog_color) : 0;
    memset(&pixel, 0, sizeof pixel);
    for (int k = 0; k < 3; k++)
        pixel.eye[k] = sun->place[k][3];
    pixel.eye[3] = mirror.picture ? seen : 0;
    pixel.level[0] = mirror.height_now;
    pixel.screen[0] = 1 / (float)width;
    pixel.screen[1] = 1 / (float)height_in_pixels;
    pixel.screen[2] = constants[96 + 13][0];
    pixel.screen[3] = constants[96 + 13][1];
    memcpy(pixel.fog, vertex->fog, sizeof pixel.fog);
    if (level)
        memcpy(pixel.shore, level->place, sizeof pixel.shore);
    memcpy(pixel.sun, day->direction, sizeof pixel.sun);
    pixel.sun[3] = sunlight_shines();
    read_drift(pixel.drift);
    SDL_LockSpinlock(&figure_lock);
    pixel.state[0] = (float)figure.time;
    for (int i = 0; i < RINGS && figure.there && figure.at[1] < height + 0.9f && figure.at[1] > height - 2.0f; i++)
        if (rings[i].age < 1 && rings[i].strong > 0)
            memcpy(pixel.rings[count++], (const float[4]){ rings[i].at[0], rings[i].at[1], rings[i].age, rings[i].strong }, sizeof pixel.rings[0]);
    SDL_UnlockSpinlock(&figure_lock);
    pixel.state[1] = (float)count;
    pixel.state[2] = blended;
}

bool water_is_at(float height)
{
    for (int i = 0; i < heights.count; i++)
        if (fabsf(heights.at[i] - height) < 0.4f)
            return true;
    return false;
}

const void *water_pixel(uint32_t *size)
{
    *size = sizeof pixel;
    return &pixel;
}

void water_pictures(SDL_GPUTextureSamplerBinding out[WATER_PICTURES - 1])
{
    const WaterLevel *level = shown[sunlight_slot()];

    out[0] = (SDL_GPUTextureSamplerBinding){ waves, repeats };
    out[3] = (SDL_GPUTextureSamplerBinding){ nets, repeats };
    out[1] = (SDL_GPUTextureSamplerBinding){ level && level->shore ? level->shore : nothing, clamps };
    out[2] = (SDL_GPUTextureSamplerBinding){ mirror.picture ? mirror.picture : nothing, clamps };
}

/* ---- what only mirrors ---- */

void water_shine(WaterKind kind, bool blended, uint32_t width, uint32_t height_in_pixels, const float fog_color[4])
{
    memset(&shine, 0, sizeof shine);
    for (int k = 0; k < 3; k++) {
        shine.eye[k] = sunlight_vertex()->place[k][3];
        shine.empty[k] = fog_color[k];
    }
    shine.eye[3] = ask_for_mirror(height_in_pixels, fog_color);
    shine.screen[0] = 1 / (float)width;
    shine.screen[1] = 1 / (float)height_in_pixels;
    shine.screen[2] = mirror.height_now;
    shine.screen[3] = blended;
    read_drift(shine.drift);
    memcpy(shine.look, shines[kind].look, sizeof shine.look);
    memcpy(shine.more, shines[kind].more, sizeof shine.more);
}

const void *water_shine_pixel(uint32_t *size)
{
    *size = sizeof shine;
    return &shine;
}

void water_shine_pictures(SDL_GPUTextureSamplerBinding out[SHINE_PICTURES])
{
    out[0] = (SDL_GPUTextureSamplerBinding){ waves, repeats };
    out[1] = (SDL_GPUTextureSamplerBinding){ mirror.picture ? mirror.picture : nothing, clamps };
    out[2] = (SDL_GPUTextureSamplerBinding){ nets, repeats };
}

/* ---- the shaders ---- */

static const char *const shine_text =
    "layout(std140, set = 3, binding = SHINE) uniform Shine { vec4 shine_eye, shine_screen, shine_empty, shine_drift[2], shine_look, shine_more; };\n"
    "vec4 shines(vec4 own, vec3 corner) {\n"
    "    vec3 view = shine_eye.xyz - sun_at;\n"
    "    float far = length(view), level = smoothstep(0.93, 0.985, corner.y) * (1.0 - smoothstep(0.15, 0.5, abs(sun_at.y - shine_screen.z))) * shine_eye.w;\n"
    "    if (level <= 0.0 || view.y <= 0.0)\n"
    "        return own;\n"
    "    view /= far;\n"
    "    vec2 p = sun_at.xz;\n"
    "    const mat2 first = mat2(0.829, 0.559, -0.559, 0.829), second = mat2(0.342, -0.940, 0.940, 0.342);\n"
    "    vec3 a = texture(shine_waves, first * p / 21.0 + shine_drift[0].xy * 1.6).xyz, b = texture(shine_waves, second * p / 6.7 + shine_drift[0].zw * 1.6).xyz;\n"
    "    vec2 lean = (a.xy * first * 0.050 + b.xy * second * 0.045) * shine_look.x;\n"
    /* Ice is a little uneven and has scratches, which stay where they are. */
    "    vec4 worn = shine_look.x > 0.0 ? vec4(0.0) : texture(shine_nets, p / 13.0);\n"
    "    if (shine_look.x <= 0.0)\n"
    "        lean = texture(shine_waves, p / 17.0).xy * 0.0045 + (worn.r - 0.4) * 0.006;\n"
    "    vec3 normal = normalize(vec3(-lean.x, 1.0, -lean.y));\n"
    "    float sees = max(dot(view, normal), 0.0), bounce = mix(shine_look.z, shine_look.w, pow(1.0 - sees, 3.6)) * level;\n"
    "    vec2 ahead = normalize(-view.xz + vec2(1e-5)), at_pixel = gl_FragCoord.xy * shine_screen.xy;\n"
    "    vec2 shift = vec2(dot(lean, vec2(-ahead.y, ahead.x)) * 0.22, dot(lean, ahead) * 0.50);\n"
    "    const vec2 around[8] = vec2[8](vec2(-0.33, -0.90), vec2(0.71, -0.62), vec2(-0.87, 0.10), vec2(0.18, -0.21), vec2(0.93, 0.31), vec2(-0.48, 0.77), vec2(0.36, 0.86), vec2(-0.25, 0.33));\n"
    "    vec4 shows = vec4(0.0);\n"
    "    for (int i = 0; i < 8; i++)\n"
    "        shows += texture(shine_mirror, clamp(at_pixel + shift * (0.6 + 0.1 * float(i)) + around[i] * shine_look.y * vec2(0.75, 1.6), vec2(0.002), vec2(0.998))) / 8.0;\n"
    "    float light = dot(shows.rgb, vec3(0.3, 0.59, 0.11)), below = max(dot(own.rgb, vec3(0.3, 0.59, 0.11)), 0.02);\n"
    "    vec3 back = mix(shows.rgb, own.rgb / below * light, shine_more.x);\n"
    "    back += shine_more.y * max(dot(lean, ahead) * 14.0, 0.0) * light;\n"
    "    bounce *= 1.0 - 0.35 * worn.r;\n"
    "    if (shine_screen.w < 0.5)\n"
    "        return vec4(mix(own.rgb, back, bounce), own.a);\n"
    "    float alpha = 1.0 - (1.0 - own.a) * (1.0 - bounce);\n"
    "    return vec4((own.rgb * own.a * (1.0 - bounce) + back * bounce) / max(alpha, 0.01), alpha);\n"
    "}\n";

void water_shine_write(Text *out, int first_picture)
{
    static const char *const names[SHINE_PICTURES] = { "shine_waves", "shine_mirror", "shine_nets" };

    for (int i = 0; i < SHINE_PICTURES; i++)
        text_add(out, "layout(set = 2, binding = %d) uniform sampler2D %s;\n", first_picture + i, names[i]);
    text_add(out, "#define SHINE %d\n%s", SHINE_DATA, shine_text);
}


static const char *const shader_text =
    "layout(std140, set = 3, binding = 0) uniform Draw { vec4 factor0[8], factor1[8], final0, final1, fog_color; };\n"
    "layout(std140, set = 3, binding = 1) uniform Water {\n"
    "    vec4 eye, screen, fog, level, drift[2], shore, sun, state, rings[RINGS];\n"
    "};\n"
    "layout(location = 0) out vec4 result;\n"
    "layout(set = 2, binding = 0) uniform sampler2D own;\nlayout(set = 2, binding = 1) uniform sampler2D waves;\n"
    "layout(set = 2, binding = 2) uniform sampler2D depths;\nlayout(set = 2, binding = 3) uniform sampler2D mirror;\n"
    "layout(set = 2, binding = 4) uniform sampler2D nets;\n"
    "layout(location = 7) in vec3 at;\nlayout(location = 8) in vec4 corner;\n"
    /* As the vertex program has it, but for each pixel: the sea has triangles that are hundreds of units long. */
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
    "const mat2 first = mat2(0.829, 0.559, -0.559, 0.829), second = mat2(0.342, -0.940, 0.940, 0.342), third = mat2(0.985, 0.174, -0.174, 0.985);\n"
    "float grey(vec3 c) { return dot(c, vec3(0.3, 0.59, 0.11)); }\n"
    "void main() {\n"
    "    vec2 p = at.xz;\n"
    "    vec4 floor_ = texture(depths, (p - shore.xy) * shore.zw);\n"
    "    float depth = floor_.r < 0.98 ? floor_.r * 2.0 : floor_.g * 14.0, edge = floor_.b * 4.0;\n"
    "    vec3 view = eye.xyz - at;\n"
    "    float far = length(view);\n"
    "    view /= far;\n"
    /* Three layers of the same waves, each turned and of another size, so that none is seen to come again. */
    "    vec3 a = texture(waves, first * p / 53.0 + drift[0].xy).xyz, b = texture(waves, second * p / 21.0 + drift[0].zw).xyz, c = texture(waves, third * p / 7.3 + drift[1].xy).xyz;\n"
    /* Their slopes are turned back. The water is calmer where it is shallow. */
    "    vec2 lean = (a.xy * first * 0.050 + b.xy * second * 0.046 + c.xy * third * 0.040) * mix(0.55, 1.0, smoothstep(0.2, 3.0, depth)) ;\n"
    /* Below a waterfall it boils. */
    "    float falls = floor_.a * 8.0, churns = 1.0 - smoothstep(0.0, 5.5, falls);\n"
    "    lean *= 1.0 + 2.5 * churns;\n"
    "    float ring = 0.0;\n"
    "    for (int i = 0; i < int(state.y); i++) {\n"
    "        vec2 off = p - rings[i].xy;\n"
    "        float away = length(off), age = rings[i].z, front = (away - 0.4 - age * 6.0) / (0.30 + 0.75 * age);\n"
    "        float much = rings[i].w * (1.0 - age) * (1.0 - age) * exp(-front * front);\n"
    "        lean += off / max(away, 0.05) * much * sin(front * 4.2) * 0.19;\n"
    "        ring += much * max(cos(front * 4.2), 0.0);\n"
    "    }\n"
    "    vec3 normal = normalize(vec3(-lean.x, 1.0, -lean.y));\n"
    /* The water's own colour is that of its picture and its paint. Looked at along the surface there is more of it. */
    /* It becomes turquoise below the sky, unless a texture pack made it another colour. */
    "    vec3 paint = color0.rgb * 2.0, mean = textureLod(own, coord0.xy, 16.0).rgb, drawn = texture(own, coord0.xy).rgb;\n"
    "    vec3 tone = mix(mean, drawn, 0.12) * paint, deep;\n"
    "    float cool = smoothstep(0.95, 1.35, tone.b / max(tone.r, 0.01));\n"
    "    deep = tone * mix(vec3(1.0), mix(vec3(0.86, 0.98, 1.05), vec3(0.55, 1.00, 1.14), smoothstep(0.05, 0.25, corner.w)), cool);\n"
    /* By night it does not glow. */
    "    vec3 bright = mix(tone * 1.4, tone * vec3(0.70, 1.75, 1.85) + vec3(0.02, 0.36, 0.40) * min(grey(tone) * 2.6, 1.0), cool);\n"
    "    float path = depth / max(sqrt(1.0 - 0.56 * (1.0 - view.y * view.y)), 0.3), thick = 1.0 - exp(-path / 3.4);\n"
    "    vec3 body = mix(bright, deep, smoothstep(0.0, 0.95, thick));\n"
    "    body *= 1.0 + 0.9 * dot(lean, vec2(0.6, 0.8)) + 0.030 * (a.z + b.z);\n"
    "    float sees = max(dot(view, normal), 0.0), bounce = 0.02 + 0.98 * pow(1.0 - sees, 5.0);\n"
    /* Far out the waves are too small to be seen, but they still turn towards whoever looks. */
    "    bounce *= mix(0.92, 0.62, smoothstep(20.0, 160.0, far));\n"
    /* A wave that leans towards the camera shows what is higher up. Several looks make the long streaks of a mirror image on moving water. */
    "    vec2 ahead = normalize(-view.xz + vec2(1e-5)), at_pixel = gl_FragCoord.xy * screen.xy;\n"
    "    vec2 shift = vec2(dot(lean, vec2(-ahead.y, ahead.x)) * 0.22, dot(lean, ahead) * 0.50) * min(edge * 0.4 + 0.2, 1.0);\n"
    "    vec4 shows = vec4(0.0);\n"
    "    float mirrors = eye.w * (1.0 - smoothstep(0.4, 2.0, abs(at.y - level.x)));\n"
    "    for (int i = 0; i < 3; i++)\n"
    "        shows += texture(mirror, clamp(at_pixel + shift * (0.55 + 0.45 * float(i)) + vec2(0.0, 0.004 * float(i - 1)), vec2(0.002), vec2(0.998))) / 3.0;\n"
    "    vec3 up = reflect(-view, normal), back = mix(mix(fog_color.rgb, mean * 1.25 + 0.12, smoothstep(0.0, 0.6, up.y)), shows.rgb, mirrors);\n"
    /* The sky takes on the colour of the water, or a purple one would make a purple sea. Land keeps most of its own. */
    "    vec3 hue = deep / max(grey(deep), 0.02);\n"
    "    back = mix(back, grey(back) * hue * 1.08, mix(0.62, 0.15, shows.a * mirrors));\n"
    /* Where the paint is solid, the water goes over into that farther out, which has no ground below it. */
    "    float covers = thick * mix(min(color0.a, 1.0), 1.0, smoothstep(0.80, 1.0, color0.a) * smoothstep(1.5, 7.0, depth));\n"
    "    if (state.z < 0.5)\n"
    "        covers = 1.0;\n"
    "    float alpha = 1.0 - (1.0 - covers) * (1.0 - bounce);\n"
    "    vec3 shown = (body * covers * (1.0 - bounce) + back * bounce) / max(alpha, 0.01);\n"
    /* The light that the waves gather lies on the ground: it stays behind when the camera moves. */
    "    vec2 below = p - view.xz / max(view.y, 0.25) * min(depth, 5.0) * 0.72 + lean * 2.0;\n"
    "    float light = min(texture(nets, below / 9.0 + drift[1].zw).b, texture(nets, (second * below) / 7.1 - drift[1].zw * 1.3).b);\n"
    "    light = smoothstep(0.10, 0.55, light) * smoothstep(0.05, 0.5, depth) * (1.0 - smoothstep(2.5, 7.0, depth)) * (1.0 - bounce) * (1.0 - smoothstep(20.0, 55.0, far)) * state.z;\n"
    "    shown = mix(shown, vec3(1.0, 1.0, 0.90), light * 0.30);\n"
    "    alpha = mix(alpha, 1.0, light * 0.30);\n"
    /* The sun on the crests, where there is a sky. */
    "    vec2 small = lean + texture(waves, second * p / 2.9 + drift[1].yx * 1.7).xy * second * 0.075;\n"
    "    float shines = max(dot(reflect(-view, normalize(vec3(-small.x, 1.0, -small.y))), sun.xyz), 0.0), spark = pow(shines, 700.0) * 1.4 + pow(shines, 40.0) * 0.06;\n"
    "    spark = min(spark * sun.w * smoothstep(0.05, 0.25, corner.w), 1.0);\n"
    "    shown += vec3(1.0, 0.95, 0.82) * spark;\n"
    "    alpha = max(alpha, spark);\n"
    /* The edge of the water runs up the sand and back again, and leaves it wet. At a wall it only rises and falls. */
    "    float noise = texture(nets, p / 61.0).a, tide = 0.5 + 0.5 * sin(state.x * 0.70 + noise * 9.0), back_at = 0.24 * (1.0 - tide) * state.z;\n"
    "    float wet = depth - back_at, near = min(edge, max(wet, 0.0) * 2.6);\n"
    /* Foam is a net of bubbles that opens the farther it is from the shore: most of it at the edge, some behind it that dissolves. */
    "    vec2 blown = lean * 1.6 + vec2(0.12, 0.09) * sin(state.x * 0.35 + noise * 6.0);\n"
    "    float cells = max(texture(nets, p / 5.3 + blown).r, texture(nets, p.yx / 3.1 - blown).g * 0.92) + 0.10 * b.z;\n"
    "    float flat_ = 1.0 - smoothstep(0.7, 2.6, depth), much = 1.0 - smoothstep(0.0, mix(0.30, 0.55 + 0.5 * tide, flat_), near);\n"
    "    float trails = fract(state.x * 0.70 / 6.2832 + noise * 9.0 / 6.2832 - 0.1), trail = exp(-pow((near - 0.7 - 2.4 * trails) / (0.35 + 0.5 * trails), 2.0)) * (1.0 - trails) * smoothstep(0.0, 0.1, trails);\n"
    "    much = max(much * mix(0.70, 0.95, flat_), trail * 0.62 * flat_);\n"
    "    float foam = smoothstep(1.0 - much, 1.22 - 0.75 * much * much, cells) * smoothstep(0.0, 0.12, much);\n"
    /* A thin line always stays where the water ends. */
    "    foam = max(foam, (1.0 - smoothstep(0.02, 0.13, wet)) * (0.35 + 0.5 * cells) * flat_);\n"
    "    float boils = smoothstep(1.05 - churns * 0.70, 1.45 - churns * 0.55, cells + 0.12 * sin(state.x * 2.3 + b.z * 2.0)) * churns * 0.75;\n"
    "    foam = clamp(max(foam, boils) + ring * 0.10, 0.0, 1.0);\n"
    "    shown = mix(shown, vec3(0.95, 0.98, 1.0) * mix(0.18, 1.0, min(grey(tone) * 2.6, 1.0)), foam * 0.88);\n"
    "    alpha = mix(alpha, 1.0, foam * 0.82);\n"
    "    if (state.z > 0.5) {\n"
    "        float under = smoothstep(0.0, 0.05, wet);\n"
    "        shown = mix(vec3(0.20, 0.15, 0.11) * min(paint + 0.2, 1.0) + back * 0.10, shown, under);\n"
    "        alpha = mix(0.34 * smoothstep(0.02, 0.16, depth), alpha, under) * smoothstep(0.0, 0.30, color0.a + 0.01);\n"
    "    }\n"
    /* From below one sees out only through a round window overhead. Around it the surface shows the water itself. */
    "    if (view.y < 0.0) {\n"
    "        float window = smoothstep(0.52, 0.80, dot(-view, normal) + 0.35 * dot(lean, vec2(0.7, 0.7)));\n"
    "        float glitter = smoothstep(0.25, 0.75, min(texture(nets, p / 9.0 + drift[1].zw).b, texture(nets, (second * p) / 7.1 - drift[1].zw * 1.3).b));\n"
    "        shown = mix(tone * 1.05 + 0.03, bright * 1.35, window * 0.75) * (1.0 + 1.5 * dot(lean, vec2(0.6, 0.8))) + vec3(0.7, 0.9, 0.9) * (glitter * 0.30 * window + ring * 0.12);\n"
    "        alpha = mix(0.90, 0.38, window) * clamp(color0.a * 1.3, 0.0, 1.0);\n"
    "    }\n"
    "    float clear = fog_factor(clamp(screen.z * gl_FragCoord.w + screen.w, 0.0, 1.0));\n"
    "    result = vec4(clamp(mix(fog_color.rgb, shown, clear), 0.0, 1.0), clamp(alpha, 0.0, 1.0));\n"
    "}\n";

void water_shader_write(Text *out)
{
    text_add(out, "#version 450\n#define RINGS %d\n", RINGS);
    shader_varyings(out, "in", "in", 0);
    text_add(out, "%s", shader_text);
}
