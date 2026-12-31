#include "sunlight.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "commands.h"
#include "hash.h"
#include "vertices.h"

/* How far the land goes over to its second paint, and in which frame it was drawn last. */
typedef struct { float much; uint32_t frame; } Healed;

struct SunLevel {
    uint8_t (*corners)[4];
    SunPaint *paint;
    SDL_GPUTexture *texture;
    SunMap map;                 /* without its texels */
    SunShare share;
    bool night;
    Healed *healed;             /* for each mesh */
    uint32_t mesh_count;
};

typedef struct { SunPlace *list; uint32_t count; } Places;

static SDL_GPUDevice *device;
static SDL_GPUSampler *sampler;
static SDL_GPUTexture *nothing;            /* one texel, until there is a ground */
static SDL_Mutex *lock;
static struct { SunLevel *level; Places places; SunPaint *paint; bool level_changed, places_changed; } next[SUN_LEVELS];
/* What is painted anew comes in slowly, so each remembers since when it is seen. */
typedef struct { SunLevel *level; Places places; Uint64 seen_since; float paint; SunPixel pixel; } Shown;
static Shown shown[SUN_LEVELS], *here = shown;             /* the one of the last batch asked for */
static int strength;

/* From the world to the screen, of this frame or the last one: x, y and w for each axis and the origin. */
static double camera[4][3];
static bool camera_known, camera_fresh, land_seen;         /* the last two in this frame */
static SunVertex vertex;
static double world[4][3];                  /* from the screen */
static bool full, on_land;                  /* the last batch asked for */
static const SunPlace *last_place;
static const BounceCorner *painted;
static float paint_strength;
/* Cloud City has no land that is the world's own, so what is placed there tells where the camera is. Some of it swings, though, and
 * only what agreed with the others in the last frame is believed. */
typedef struct { uint32_t first; float at[3]; double eye[3], camera[4][3]; } Witness;
enum { WITNESSES = 256 };
static Witness heard[WITNESSES], steady[WITNESSES];
static int heard_count, steady_count;
static int kept_count;                      /* figures of this frame */
static uint32_t frame;

/* ---- matrices ---- */

static void read_matrix(const float (*constants)[4], double out[4][3])
{
    for (int i = 0; i < 4; i++) {
        const float *c = constants[96 + i];

        out[i][0] = c[0];
        out[i][1] = c[1];
        out[i][2] = c[3];
    }
}

static bool invert(double m[4][3], double out[3][3])
{
    double size = 0;

    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            out[j][i] = m[(i + 1) % 3][(j + 1) % 3] * m[(i + 2) % 3][(j + 2) % 3] - m[(i + 1) % 3][(j + 2) % 3] * m[(i + 2) % 3][(j + 1) % 3];
    for (int j = 0; j < 3; j++)
        size += m[0][j] * out[j][0];
    if (fabs(size) < 1e-9)
        return false;
    for (int i = 0; i < 9; i++)
        out[i / 3][i % 3] /= size;
    return true;
}

/* out = a * b, for matrices whose last row moves. */
static void combine(double out[4][3], double a[4][3], double b[4][3])
{
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 3; j++) {
            out[i][j] = i == 3 ? b[3][j] : 0;
            for (int k = 0; k < 3; k++)
                out[i][j] += a[i][k] * b[k][j];
        }
}

static bool undo(double m[4][3], double out[4][3])
{
    double turn[3][3];

    if (!invert(m, turn))
        return false;
    memcpy(out, turn, sizeof turn);
    for (int j = 0; j < 3; j++)
        out[3][j] = -(m[3][0] * turn[0][j] + m[3][1] * turn[1][j] + m[3][2] * turn[2][j]);
    return true;
}

/* ---- the level ---- */

static SDL_GPUTexture *upload(SDL_GPUTextureFormat format, uint32_t width, uint32_t height, const void *pixels, uint32_t each)
{
    const SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = width, .height = height, .layer_count_or_depth = 1, .num_levels = 1
    };
    const uint32_t size = width * height * each;
    const SDL_GPUTransferBufferCreateInfo room = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = size };
    SDL_GPUTexture *texture = SDL_GPUTextureSupportsFormat(device, info.format, info.type, info.usage) ? SDL_CreateGPUTexture(device, &info) : NULL;
    SDL_GPUTransferBuffer *transfer = texture ? SDL_CreateGPUTransferBuffer(device, &room) : NULL;
    SDL_GPUCommandBuffer *commands = transfer ? SDL_AcquireGPUCommandBuffer(device) : NULL;
    void *memory = commands ? SDL_MapGPUTransferBuffer(device, transfer, false) : NULL;

    if (memory) {
        const SDL_GPUTextureTransferInfo source = { .transfer_buffer = transfer, .pixels_per_row = width, .rows_per_layer = height };
        const SDL_GPUTextureRegion target = { .texture = texture, .w = width, .h = height, .d = 1 };
        SDL_GPUCopyPass *copy;
        SDL_GPUFence *fence;

        memcpy(memory, pixels, size);
        SDL_UnmapGPUTransferBuffer(device, transfer);
        copy = SDL_BeginGPUCopyPass(commands);
        SDL_UploadToGPUTexture(copy, &source, &target, false);
        SDL_EndGPUCopyPass(copy);
        fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
        if (fence) {
            SDL_WaitForGPUFences(device, true, &fence, 1);
            SDL_ReleaseGPUFence(device, fence);
        }
    } else {
        fprintf(stderr, "[SUN] no room on the card for a map of %u x %u: %s\n", width, height, SDL_GetError());
        if (commands)
            SDL_CancelGPUCommandBuffer(commands);
        SDL_ReleaseGPUTexture(device, texture);
        texture = NULL;
    }
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    return texture;
}

struct SunPaint { Bounce *bounce; SDL_GPUTexture *heights, *open; };

SunPaint *sunlight_paint_make(Bounce *bounce)
{
    SunPaint *paint = device && bounce ? SDL_calloc(1, sizeof *paint) : NULL;
    const Ground *ground = paint ? bounce_ground(bounce) : NULL;

    if (!paint) {
        bounce_free(bounce);
        return NULL;
    }
    paint->bounce = bounce;
    if (ground) {
        paint->heights = upload(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UNORM, ground->width, ground->height, ground->heights, sizeof *ground->heights);
        paint->open = upload(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, ground->width, ground->height, ground->open, sizeof *ground->open);
    }
    return paint;
}

static void let_go(SDL_GPUTexture *texture, bool was_drawn)
{
    if (texture && was_drawn)
        commands_release(texture);
    else if (texture)
        SDL_ReleaseGPUTexture(device, texture);
}

static void forget_paint(SunPaint *paint, bool was_drawn)
{
    if (!paint)
        return;
    let_go(paint->heights, was_drawn);
    let_go(paint->open, was_drawn);
    bounce_free(paint->bounce);
    SDL_free(paint);
}

void sunlight_paint_free(SunPaint *paint)
{
    forget_paint(paint, false);
}

SunLevel *sunlight_make(const SunMap *map, uint8_t (*corners)[4], uint32_t mesh_count, SunShare share, bool night)
{
    SunLevel *level = device ? SDL_calloc(1, sizeof *level) : NULL;

    if (level)
        *level = (SunLevel){ corners, NULL, map ? upload(SDL_GPU_TEXTUREFORMAT_R16_UNORM, map->width, map->height, map->nearness, 2) : NULL, map ? *map : (SunMap){ 0 }, share, night,
                              SDL_calloc(SDL_max(mesh_count, 1u), sizeof(Healed)), mesh_count };
    if (level && corners && level->healed && (!map || level->texture))
        return level;
    if (level)
        SDL_free(level->healed);
    SDL_free(level);
    SDL_free(corners);
    return NULL;
}

static void forget(SunLevel *level, bool was_drawn)
{
    if (!level)
        return;
    let_go(level->texture, was_drawn);
    SDL_free(level->corners);
    SDL_free(level->healed);
    forget_paint(level->paint, was_drawn);
    SDL_free(level);
}

static int SDLCALL by_first(const void *a, const void *b)
{
    const uint32_t x = ((const SunPlace *)a)->first, y = ((const SunPlace *)b)->first;

    return x < y ? -1 : x > y;
}

void sunlight_show(int slot, SunLevel *level)
{
    if (!device)
        return;
    SDL_LockMutex(lock);
    forget(next[slot].level, false);
    SDL_free(next[slot].places.list);
    forget_paint(next[slot].paint, false);
    next[slot].paint = NULL;
    next[slot].level = level;
    next[slot].places = (Places){ 0 };
    next[slot].level_changed = next[slot].places_changed = true;
    SDL_UnlockMutex(lock);
}

void sunlight_paint_anew(int slot, SunPaint *paint)
{
    SDL_LockMutex(lock);
    forget_paint(next[slot].paint, false);
    next[slot].paint = paint;
    SDL_UnlockMutex(lock);
}

void sunlight_place(int slot, SunPlace *list, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
        list[i].first &= 0x7FFFFFFF;
    SDL_qsort(list, count, sizeof *list, by_first);
    SDL_LockMutex(lock);
    SDL_free(next[slot].places.list);
    next[slot].places = (Places){ list, count };
    next[slot].places_changed = true;
    SDL_UnlockMutex(lock);
}

void sunlight_start(SDL_GPUDevice *gpu)
{
    const SDL_GPUSamplerCreateInfo info = {
        .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE
    };

    lock = SDL_CreateMutex();
    sampler = SDL_CreateGPUSampler(gpu, &info);
    device = gpu;
    nothing = upload(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, 1, &(const uint32_t){ 0 }, 4);
}

void sunlight_set(int wanted, int painted_anew)
{
    strength = wanted;
    paint_strength = painted_anew > 1 ? 1.0f : painted_anew ? 0.55f : 0.0f;
}

static float mean(const float color[3])
{
    return 0.3f * color[0] + 0.59f * color[1] + 0.11f * color[2];
}

/* A level that is painted dark would go black below the same shadow, and one with little land in the sun would be all shadow. The
 * darker the paint, the milder is the shadow, and both are made brighter until the whole level is as bright as it was, or a fifth
 * less where the paint is bright. */
static void read_light(const SunLevel *level, SunPixel *pixel)
{
    static const float day[3] = { 1.13f, 1.04f, 0.90f }, moon[3] = { 0.96f, 1.06f, 1.18f }, shade[3] = { 0.54f, 0.55f, 0.78f }, brightest = 1.35f;
    const float *const light = level->night ? moon : day;
    const float amount = strength > 1 ? 1.0f : 0.55f, bright = SDL_clamp((level->share.brightness - 0.25f) / 0.6f, 0.0f, 1.0f);
    float lift;

    for (int i = 0; i < 3; i++) {
        pixel->light[i] = 1 + (light[i] - 1) * amount;
        pixel->shade[i] = 1 + (shade[i] - 1) * amount * (0.55f + 0.45f * bright);
    }
    lift = (1 - 0.22f * bright) / (level->share.lit * mean(pixel->light) + (1 - level->share.lit) * mean(pixel->shade));
    lift = SDL_clamp(lift, 1.0f, brightest);
    for (int i = 0; i < 3; i++) {
        pixel->light[i] *= lift;
        pixel->shade[i] *= lift;
    }
    /* From where to where paint counts as dark. */
    pixel->light[3] = 0.05f + 0.07f * bright;
    pixel->shade[3] = 0.25f + 0.25f * bright;
}

static bool agree(const double a[3], const double b[3])
{
    return fabs(a[0] - b[0]) + fabs(a[1] - b[1]) + fabs(a[2] - b[2]) < 0.05;
}

/* Parts of one thing swing together, so only what stands elsewhere counts. */
static void compare_witnesses(void)
{
    const double *eye = NULL;
    double from_land[4][3];
    int most = -1;

    if (!heard_count && !land_seen)
        return;
    if (land_seen && undo(camera, from_land))
        eye = from_land[3];
    for (int i = 0; !land_seen && i < heard_count && most <= heard_count / 2; i++) {
        int others = 0;

        for (int j = 0; j < heard_count; j++)
            others += agree(heard[i].eye, heard[j].eye) && memcmp(heard[i].at, heard[j].at, sizeof heard[i].at);
        if (others > most) {
            most = others;
            eye = heard[i].eye;
            memcpy(camera, heard[i].camera, sizeof camera);
            camera_known = true;
        }
    }
    steady_count = 0;
    for (int i = 0; eye && i < heard_count; i++)
        if (agree(heard[i].eye, eye))
            steady[steady_count++] = heard[i];
    heard_count = 0;
}

/* Called with the lock held. */
static void take_next(int slot)
{
    Shown *const to = &shown[slot];

    if (next[slot].level_changed) {
        forget(to->level, true);
        to->level = next[slot].level;
        next[slot].level = NULL;
        next[slot].level_changed = false;
    }
    if (next[slot].paint && to->level) {
        forget_paint(to->level->paint, true);
        to->level->paint = next[slot].paint;
        next[slot].paint = NULL;
        to->seen_since = SDL_GetTicks();
    }
    if (next[slot].places_changed) {
        SDL_free(to->places.list);
        to->places = next[slot].places;
        next[slot].places = (Places){ 0 };
        next[slot].places_changed = false;
    }
}

static void read_level(Shown *to)
{
    const SunMap *map = &to->level->map;
    SunPixel *pixel = &to->pixel;

    read_light(to->level, pixel);
    memcpy(pixel->across, map->across, sizeof pixel->across);
    memcpy(pixel->down, map->down, sizeof pixel->down);
    memcpy(pixel->toward, map->toward, sizeof pixel->toward);
    memcpy(pixel->direction, map->direction, sizeof map->direction);
    pixel->size[0] = 1.0f / (float)map->width;
    pixel->size[1] = 1.0f / (float)map->height;
    pixel->size[2] = map->span;
    pixel->size[3] = map->texel;
}

void sunlight_next_frame(void)
{
    bool any = false;

    SDL_LockMutex(lock);
    for (int i = 0; i < SUN_LEVELS; i++) {
        take_next(i);
        any |= shown[i].level != NULL;
    }
    SDL_UnlockMutex(lock);
    /* From one level to another through the atlas there are none for a while. A neighbour that comes or goes changes nothing. */
    if (!any) {
        camera_known = land_seen = false;
        heard_count = steady_count = 0;
    }
    compare_witnesses();
    camera_fresh = land_seen = false;
    /* Those that no land asked for. */
    kept_count = 0;
    frame++;
    for (int i = 0; i < SUN_LEVELS; i++) {
        Shown *const to = &shown[i];

        to->paint = paint_strength * SDL_min((float)(SDL_GetTicks() - to->seen_since) / 1500.0f, 1.0f);
        to->pixel.figures[0] = 0;
        memcpy(to->pixel.figure_whole, (const float[4]){ 1, 1, 0, 0 }, sizeof to->pixel.figure_whole);
        if (to->level && to->level->texture)
            read_level(to);
    }
}

/* ---- the land ---- */

/* The first place with these corners; others follow it. */
static const SunPlace *find(const Places *places, uint32_t address)
{
    enum { CORNER = 24 };
    uint32_t low = 0, high = places->count;

    while (low < high) {
        const uint32_t middle = (low + high) / 2;

        if (places->list[middle].first + CORNER * places->list[middle].count <= address)
            low = middle + 1;
        else
            high = middle;
    }
    return low < places->count && places->list[low].first <= address ? &places->list[low] : NULL;
}

static bool is_land(const SunPlace *place)
{
    return place->matrix[0][0] == 1 && place->matrix[1][1] == 1 && place->matrix[2][2] == 1 && !place->matrix[3][0] && !place->matrix[3][1]
           && !place->matrix[3][2];
}

/* Of all places where these corners are drawn, the one that fits the camera best. That can be the last frame's: some batches come
 * before the land, whose matrix is the camera's own. NULL when it cannot be told yet. */
static const SunPlace *place_of(const Places *places, const SunPlace *first, double drawn[4][3])
{
    const SunPlace *best = NULL, *after = first + 1, *const end = places->list + places->count;
    double least = 0;

    if (after == end || after->first != first->first)
        return first;
    for (const SunPlace *each = first; camera_known && each < end && each->first == first->first; each++) {
        double off = 0;

        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 3; j++) {
                double sum = i == 3 ? camera[3][j] : 0;

                for (int k = 0; k < 3; k++)
                    sum += each->matrix[i][k] * camera[k][j];
                off += fabs(sum - drawn[i][j]);
            }
        if (!best || off < least) {
            best = each;
            least = off;
        }
    }
    return best;
}

/* What this says about the camera, taken for true if it was right the last time. */
static bool hear(const SunPlace *place, double drawn[4][3])
{
    Witness *const told = &heard[SDL_min(heard_count, WITNESSES - 1)];
    double back[4][3], model[4][3];

    for (int i = 0; i < 12; i++)
        model[i / 3][i % 3] = place->matrix[i / 3][i % 3];
    if (!undo(drawn, back))
        return false;
    combine(world, back, model);
    if (!undo(model, back))
        return false;
    combine(told->camera, back, drawn);
    told->first = place->first;
    memcpy(told->at, place->matrix[3], sizeof told->at);
    memcpy(told->eye, world[3], sizeof told->eye);
    heard_count = SDL_min(heard_count + 1, WITNESSES - 1);
    for (int i = 0; i < steady_count && !camera_fresh; i++)
        if (steady[i].first == told->first && !memcmp(steady[i].at, told->at, sizeof told->at)) {
            memcpy(camera, told->camera, sizeof camera);
            camera_known = camera_fresh = true;
        }
    return true;
}

int sunlight_slot(void)
{
    return (int)(here - shown);
}

static bool shines_in(const Shown *level)
{
    return strength && level->level && level->level->texture;
}

bool sunlight_shines(void)
{
    return shines_in(here);
}

enum { CORNER = 24 };

/* How far the land is healed. It goes over to its second colours, but where it was healed already as the level began they come as the first. */
static float healed_of(const Nv2aRawBatch *batch, const SunPlace *place, uint32_t address)
{
    const uint32_t colors = (batch->attributes[2].offset & 0x7FFFFFFF) - (address - place->first) / CORNER * batch->attributes[2].stride;

    return place->healed && colors == place->first + place->healed ? 1.0f : batch->constants[96 + 68][0];
}

const uint8_t (*sunlight_piece(const Nv2aRawBatch *batch))[4]
{
    enum { FLOATS = 2 };
    const uint32_t address = batch->attributes[0].offset & 0x7FFFFFFF;
    const SunPlace *first = NULL, *place;
    double drawn[4][3];
    int slot = 0;

    if (batch->inline_data || batch->attributes[0].stride != CORNER || batch->attributes[0].type != FLOATS)
        return NULL;
    while (slot < SUN_LEVELS && !(shown[slot].level && (first = find(&shown[slot].places, address))))
        slot++;
    if (!first)
        return NULL;
    here = &shown[slot];
    read_matrix(batch->constants, drawn);
    on_land = is_land(first);
    if (on_land) {
        memcpy(camera, drawn, sizeof camera);
        camera_known = camera_fresh = land_seen = true;
    }
    place = place_of(&here->places, first, drawn);
    if (!place)
        return NULL;
    if (!on_land && !land_seen && !hear(place, drawn))
        return NULL;
    if (camera_fresh && !undo(camera, world))
        return NULL;
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 4; i++)
            vertex.place[j][i] = (float)world[i][j];
    full = place->full;
    last_place = place;
    if (place->mesh < here->level->mesh_count)
        here->level->healed[place->mesh] = (Healed){ healed_of(batch, place, address), frame };
    vertex.paint[0] = here->paint;
    painted = here->level->paint ? bounce_paint(here->level->paint->bounce) + place->corner + (address - place->first) / CORNER : &as_painted;
    return (const uint8_t (*)[4])here->level->corners + place->corner + (address - place->first) / CORNER;
}

float sunlight_healed(int slot, const uint16_t *meshes, int count)
{
    const SunLevel *level = shown[slot].level;
    Healed newest = { 0 };

    for (int i = 0; level && i < count; i++) {
        const Healed *each = meshes[i] < level->mesh_count ? &level->healed[meshes[i]] : &newest;

        if (each->frame > newest.frame || (each->frame == newest.frame && each->much > newest.much))
            newest = *each;
    }
    return newest.much;
}

const Bounce *sunlight_bounce(int slot)
{
    const SunLevel *level = shown[slot].level;

    return level && level->paint ? level->paint->bounce : NULL;
}

void sunlight_ground(SDL_GPUTextureSamplerBinding out[GROUND_PICTURES])
{
    const SunPaint *paint = here->level ? here->level->paint : NULL;

    out[0] = (SDL_GPUTextureSamplerBinding){ paint && paint->heights ? paint->heights : nothing, sampler };
    out[1] = (SDL_GPUTextureSamplerBinding){ paint && paint->open ? paint->open : nothing, sampler };
}

void sunlight_ground_place(float place[4], float size[4])
{
    const SunPaint *paint = here->level ? here->level->paint : NULL;
    const Ground *ground = paint && paint->heights && paint->open ? bounce_ground(paint->bounce) : NULL;

    memset(place, 0, 4 * sizeof *place);
    if (!ground)
        return;
    memcpy(place, (const float[4]){ ground->x, ground->z, 1 / ground->texel, here->paint }, 4 * sizeof *place);
    memcpy(size, (const float[4]){ ground->low, ground->span, (float)ground->width, (float)ground->height }, 4 * sizeof *size);
}

const BounceCorner *sunlight_paint(void)
{
    return painted;
}

bool sunlight_is_full(const Nv2aRawBatch *batch)
{
    /* The programs of the land multiply by the first, and fade with the distance by the second. */
    const float *all = batch->constants[96 + 11], *fade = batch->constants[96 + 75];

    return full && all[3] >= 1 && fade[2] <= -1e6f && fade[3] >= 1;
}

bool sunlight_sees(void)
{
    return camera_fresh;
}

const SunVertex *sunlight_vertex(void)
{
    return &vertex;
}

void sunlight_world(const float at[3], float out[3])
{
    const float (*m)[3] = (const float (*)[3])last_place->matrix;

    for (int k = 0; k < 3; k++)
        out[k] = at[0] * m[0][k] + at[1] * m[1][k] + at[2] * m[2][k] + m[3][k];
}

bool sunlight_world_of(const Nv2aRawBatch *batch, const float at[3], float out[3])
{
    double drawn[4][3], back[4][3], placed[4][3];

    if (!camera_fresh || !undo(camera, back))
        return false;
    read_matrix(batch->constants, drawn);
    combine(placed, drawn, back);
    for (int k = 0; k < 3; k++)
        out[k] = (float)(at[0] * placed[0][k] + at[1] * placed[1][k] + at[2] * placed[2][k] + placed[3][k]);
    return true;
}

bool sunlight_mirror(float height, float out[4][4])
{
    /* So steep a look up reaches the end of the depth. What lies in the mirror itself is not seen in it. */
    const double steepest = 8, above = 0.04, unit = sqrt(camera[0][2] * camera[0][2] + camera[1][2] * camera[1][2] + camera[2][2] * camera[2][2]);
    double back[4][3];

    if (!camera_fresh || !undo(camera, back) || back[3][1] <= height)
        return false;
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 4; i++) {
            double sum = i == 3 ? camera[3][j] + 2 * height * camera[1][j] : 0;

            for (int k = 0; k < 3; k++)
                sum += back[i][k] * (k == 1 ? -1 : 1) * camera[k][j];
            out[j][i] = (float)sum;
        }
    for (int i = 0; i < 4; i++)
        out[3][i] = (float)((back[i][1] - (i == 3 ? height + above : 0)) * unit / steepest);
    return true;
}

const SunPixel *sunlight_pixel(void)
{
    return &here->pixel;
}

const SunPixel *sunlight_pixel_of(int slot)
{
    return &shown[slot].pixel;
}

bool sunlight_shines_in(int slot)
{
    return shines_in(&shown[slot]);
}

float sunlight_painted(int slot)
{
    return shown[slot].level && shown[slot].level->paint ? shown[slot].paint : 0;
}

bool sunlight_is_land(void)
{
    return on_land;
}

/* ---- figures ---- */

enum { MOST_FIGURES = 128, ATTRIBUTES = 16 };
/* What the sun sees of them is a square with this many units to each side of its middle, and as many up and down. */
static const float around = 27, depth = 24;

typedef struct {
    SunFigure figure;
    Nv2aAttribute attributes[ATTRIBUTES];
    float values[ATTRIBUTES][4];
    uint32_t program[VERTEX_PROGRAM_SLOTS][4], *indices, index_room;
} Kept;

static Kept *kept;
static SDL_GPUTexture *figures;

SDL_GPUTexture *sunlight_figures_target(void)
{
    const SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
        .width = SUN_FIGURES_SIDE, .height = SUN_FIGURES_SIDE, .layer_count_or_depth = 1, .num_levels = 1
    };

    if (!figures)
        figures = SDL_CreateGPUTexture(device, &info);
    return figures;
}

void sunlight_pictures(SDL_GPUTextureSamplerBinding out[SUN_PICTURES])
{
    out[0] = (SDL_GPUTextureSamplerBinding){ here->level->texture, sampler };
    out[1] = (SDL_GPUTextureSamplerBinding){ sunlight_figures_target(), sampler };
}

void sunlight_figure(const Nv2aRawBatch *batch)
{
    bool any = false;
    Kept *to;

    for (int i = 0; i < SUN_LEVELS; i++)
        any |= shines_in(&shown[i]);
    if (!any || batch->inline_data || kept_count == MOST_FIGURES)
        return;
    if (!kept && !(kept = SDL_calloc(MOST_FIGURES, sizeof *kept)))
        return;
    to = &kept[kept_count];
    if (batch->count > to->index_room) {
        SDL_free(to->indices);
        to->index_room = 2 * batch->count;
        to->indices = SDL_malloc(to->index_room * sizeof *to->indices);
        if (!to->indices) {
            to->index_room = 0;
            return;
        }
    }
    memcpy(to->indices, batch->indices, batch->count * sizeof *to->indices);
    memcpy(to->attributes, batch->attributes, sizeof to->attributes);
    memcpy(to->values, batch->values, sizeof to->values);
    memcpy(to->program, batch->program, sizeof to->program);
    memcpy(to->figure.constants, batch->constants, sizeof to->figure.constants);
    to->figure.batch = *batch;
    to->figure.batch.indices = to->indices;
    to->figure.batch.attributes = to->attributes;
    to->figure.batch.values = (const float (*)[4])to->values;
    to->figure.batch.program = (const uint32_t (*)[4])to->program;
    to->figure.batch.constants = (const float (*)[4])to->figure.constants;
    kept_count++;
}

const SunFigure *sunlight_figure_number(int number)
{
    return &kept[number].figure;
}

static double along(const float axis[3], const double place[3])
{
    return axis[0] * place[0] + axis[1] * place[1] + axis[2] * place[2];
}

/* Where the game's own texture looks from is in the constants with which the land finds its place on it. */
static bool read_eye(const Nv2aRawBatch *land, double look[4][3], double back[3][3], double eye[3])
{
    double seen[4][3], drawn[4][3], placed[4][3], home[4][3];
    const float *u = land->constants[96 + 25], *v = land->constants[96 + 26], *w = land->constants[96 + 27];

    for (int i = 0; i < 4; i++) {
        seen[i][0] = 2.0 * u[i] - w[i];
        seen[i][1] = (double)w[i] - 2.0 * v[i];
        seen[i][2] = w[i];
    }
    /* What is placed says it from its own middle. All of Cloud City is. */
    if (on_land) {
        memcpy(look, seen, sizeof seen);
    } else {
        read_matrix(land->constants, drawn);
        combine(placed, drawn, world);
        if (!undo(placed, home))
            return false;
        combine(look, home, seen);
    }
    if (!invert(look, back))
        return false;
    for (int j = 0; j < 3; j++)
        eye[j] = -(look[3][0] * back[0][j] + look[3][1] * back[1][j] + look[3][2] * back[2][j]);
    return true;
}

/* Moves the corners as the game's program for these shadows does, each with one bone, to find where a figure lies on the map. */
static bool extent_of(const SunFigure *figure, float low[2], float high[2])
{
    enum { KNOWN = 0xEC13D694, CORNERS = 8192 };
    static float corners[CORNERS][4], bones[CORNERS][4];
    const Nv2aRawBatch *batch = &figure->batch;
    const float (*c)[4] = figure->constants, *numbers = c[104];
    const uint32_t length = vertex_program_length(batch->program, batch->program_start);
    uint32_t count;

    if (!length || (uint32_t)hash_bytes(batch->program[batch->program_start], 16ull * length, 0) != KNOWN)
        return false;
    count = vertices_numbers(batch, 0, corners, CORNERS);
    if (!count || vertices_numbers(batch, 5, bones, CORNERS) != count)
        return false;
    low[0] = low[1] = 1;
    high[0] = high[1] = -1;
    for (uint32_t i = 0; i < count; i++) {
        const int bone = 96 + (int)floorf(bones[i][2] * numbers[3] + numbers[2] + 0.001f);
        float at[2] = { c[99][0], c[99][1] };

        if (bone < 0 || bone + 3 > VERTEX_CONSTANTS)
            return false;
        for (int j = 0; j < 3; j++) {
            const float *row = c[bone + j], *p = corners[i];
            const float moved = (row[0] * p[0] + row[1] * p[1] + row[2] * p[2] + row[3] * p[3]) * numbers[1];

            at[0] += moved * c[96 + j][0];
            at[1] += moved * c[96 + j][1];
        }
        for (int j = 0; j < 2; j++) {
            low[j] = SDL_min(low[j], at[j]);
            high[j] = SDL_max(high[j], at[j]);
        }
    }
    return true;
}

static void widen(float area[4], const float by[4])
{
    for (int i = 0; i < 4; i++)
        area[i] = i < 2 ? SDL_min(area[i], by[i]) : SDL_max(area[i], by[i]);
}

/* Where the shader looks for this figure. Those that overlap are one. */
static void add_area(const SunFigure *figure, SunPixel *to)
{
    static const float soft = 4.0f / SUN_FIGURES_SIDE;
    const int count = (int)to->figures[0];
    float low[2], high[2], area[4] = { 0.01f, 0.01f, 0.99f, 0.99f };
    int at = 0;

    if (extent_of(figure, low, high)) {
        area[0] = SDL_max(area[0], 0.5f + 0.5f * low[0] - soft);
        area[1] = SDL_max(area[1], 0.5f - 0.5f * high[1] - soft);
        area[2] = SDL_min(area[2], 0.5f + 0.5f * high[0] + soft);
        area[3] = SDL_min(area[3], 0.5f - 0.5f * low[1] + soft);
    }
    if (area[0] >= area[2] || area[1] >= area[3])
        return;
    while (at < count && (area[0] > to->figure_area[at][2] || area[2] < to->figure_area[at][0] || area[1] > to->figure_area[at][3]
                          || area[3] < to->figure_area[at][1]))
        at++;
    if (at == count && count < SUN_AREAS) {
        to->figures[0] = (float)(count + 1);
        memcpy(to->figure_area[at], area, sizeof area);
    }
    widen(to->figure_area[SDL_min(at, SUN_AREAS - 1)], area);
    widen(to->figure_whole, area);
}

bool sunlight_figures_wait(void)
{
    return kept_count && !camera_fresh;
}

int sunlight_figures(const Nv2aRawBatch *land)
{
    enum { ABOVE = 52 };
    const SunMap *map = &here->level->map;
    SunPixel *const pixel = &here->pixel;
    const float *toward = map->direction, step = 2 * around / SUN_FIGURES_SIDE;
    double look[4][3], back[3][3], eye[3], middle[3];
    const int count = kept_count;
    float axes[3][3];

    if (!camera_fresh)
        return 0;
    kept_count = 0;
    if (!count || !read_eye(land, look, back, eye))
        return 0;
    eye[1] -= ABOVE;
    for (int i = 0; i < 3; i++) {
        axes[0][i] = map->across[i] * map->texel;
        axes[1][i] = map->down[i] * map->texel;
        axes[2][i] = toward[i];
    }
    /* In whole texels, or the edges of the shadows would crawl while the figure walks. */
    for (int i = 0; i < 3; i++)
        middle[i] = floor(along(axes[i], eye) / step) * step;
    for (int i = 0; i < 3; i++) {
        pixel->figure_across[i] = axes[0][i] / (2 * around);
        pixel->figure_down[i] = axes[1][i] / (2 * around);
        pixel->figure_away[i] = -axes[2][i] / (2 * depth);
    }
    pixel->figure_across[3] = (float)(0.5 - middle[0] / (2 * around));
    pixel->figure_down[3] = (float)(0.5 - middle[1] / (2 * around));
    pixel->figure_away[3] = (float)(0.5 + middle[2] / (2 * depth));
    pixel->figures[1] = SUN_FIGURES_SIDE;
    /* The colours hold it in steps of 0.19 units: a sharp limit would draw them on the ground around the feet. */
    pixel->figures[2] = 0.1f / (2 * depth);
    pixel->figures[3] = 2 * depth / 0.4f;
    for (int n = 0; n < count; n++) {
        float (*c)[4] = kept[n].figure.constants;
        double drawn[4][3];

        read_matrix((const float (*)[4])c, drawn);
        for (int i = 0; i < 4; i++) {
            double place[3];

            for (int j = 0; j < 3; j++) {
                place[j] = 0;
                for (int k = 0; k < 3; k++)
                    place[j] += (drawn[i][k] - (i == 3 ? look[3][k] : 0)) * back[k][j];
            }
            c[96 + i][0] = (float)((along(axes[0], place) - (i == 3 ? middle[0] : 0)) / around);
            c[96 + i][1] = (float)(-(along(axes[1], place) - (i == 3 ? middle[1] : 0)) / around);
            c[96 + i][2] = (float)(-(along(axes[2], place) - (i == 3 ? middle[2] : 0)) / (2 * depth) + (i == 3 ? 0.5 : 0));
            c[96 + i][3] = i == 3;
        }
        add_area(&kept[n].figure, pixel);
    }
    /* A figure in a passage throws its shadow into the next level too. */
    for (int i = 0; i < SUN_LEVELS; i++)
        if (&shown[i] != here)
            memcpy(shown[i].pixel.figure_across, pixel->figure_across, sizeof *pixel - offsetof(SunPixel, figure_across));
    return count;
}
