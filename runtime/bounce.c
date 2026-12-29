#include "bounce.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL.h>

#include "rays.h"

/* Large pieces of lava are cut until they are as small as this, and sorted into columns this wide. */
static const float finest = 3, column = 8, reach = 16, gain = 2;

typedef struct { float at[3], normal[3], color[3], area; uint32_t next; } Source;
typedef struct { Source *list; uint32_t count, room; } Sources;

static float dot(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static float distance(const float a[3], const float b[3])
{
    return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

static void cut(Sources *out, const float a[3], const float b[3], const float c[3], const float color[3], int depth)
{
    enum { DEEPEST = 12 };
    const float *corner[3] = { a, b, c };
    float normal[3], area, middle[3];
    int longest = 0;
    Source *to;

    for (int i = 1; i < 3; i++)
        if (distance(corner[i], corner[(i + 1) % 3]) > distance(corner[longest], corner[(longest + 1) % 3]))
            longest = i;
    if (depth < DEEPEST && distance(corner[longest], corner[(longest + 1) % 3]) > finest) {
        const float *from = corner[longest], *until = corner[(longest + 1) % 3], *other = corner[(longest + 2) % 3];

        for (int k = 0; k < 3; k++)
            middle[k] = (from[k] + until[k]) / 2;
        cut(out, from, middle, other, color, depth + 1);
        cut(out, middle, until, other, color, depth + 1);
        return;
    }
    for (int k = 0; k < 3; k++) {
        const int i = (k + 1) % 3, j = (k + 2) % 3;

        normal[k] = (b[i] - a[i]) * (c[j] - a[j]) - (b[j] - a[j]) * (c[i] - a[i]);
        middle[k] = (a[k] + b[k] + c[k]) / 3;
    }
    area = sqrtf(dot(normal, normal));
    if (area < 1e-4f)
        return;
    if (out->count == out->room) {
        Source *more = SDL_realloc(out->list, (out->room = out->room ? 2 * out->room : 1024) * sizeof *more);

        if (!more) {
            out->room = out->count;
            return;
        }
        out->list = more;
    }
    to = &out->list[out->count++];
    for (int k = 0; k < 3; k++) {
        to->at[k] = middle[k];
        to->normal[k] = normal[k] / area;
        to->color[k] = color[k];
    }
    to->area = area / 2;
}

enum { BUCKETS = 1 << 14, NOBODY = 0xFFFFFFFF };

static uint32_t bucket_of(int x, int z)
{
    return ((uint32_t)x * 73856093u ^ (uint32_t)z * 19349663u) % BUCKETS;
}

struct Bounce { Sources sources; uint32_t buckets[BUCKETS]; BounceCorner *paint; Ground ground; };

/* What all lava near a place gives it. Which way round its triangles are does not matter: they shine to both sides. Without a normal
 * the place takes it from everywhere. */
static void receive(const Bounce *bounce, const float at[3], const float *normal, float sum[3], float from[3])
{
    const int x = (int)floorf(at[0] / column), z = (int)floorf(at[2] / column), around = (int)ceilf(reach / column);

    for (int i = x - around; i <= x + around; i++)
        for (int j = z - around; j <= z + around; j++)
            for (uint32_t of = bounce->buckets[bucket_of(i, j)]; of != NOBODY; of = bounce->sources.list[of].next) {
                const Source *source = &bounce->sources.list[of];
                float to[3], far, fades, much;

                if ((int)floorf(source->at[0] / column) != i || (int)floorf(source->at[2] / column) != j || (far = distance(source->at, at)) >= reach)
                    continue;
                for (int k = 0; k < 3; k++)
                    to[k] = (source->at[k] - at[k]) / (far + 0.5f);
                fades = 1 - far * far / (reach * reach);
                much = gain * source->area * fades * fades * (0.4f + 0.6f * fabsf(dot(source->normal, to))) / (SDL_PI_F * (far * far + 4));
                if (normal)
                    much *= SDL_max(0.35f + 0.65f * dot(normal, to), 0.0f);
                for (int k = 0; k < 3; k++) {
                    sum[k] += source->color[k] * much;
                    from[k] += to[k] * much;
                }
            }
}

/* ---- how open a corner is ---- */

enum { DIRECTIONS = 72, BATCH = 1024 };
/* How far a ray goes, and how much of the light corners lose and get from around them. */
static const float near_by = 9, darker = 1.5f, colored = 0.9f;

typedef struct { float closed, color[3]; bool buried; } Around;
typedef struct Work {
    const Land *land;
    Rays *rays;
    float ways[DIRECTIONS][3], lift;
    uint32_t *same;             /* for each corner the first one that has its place and normal */
    Around *out;
    Ground *ground;
    void (*job)(struct Work *work, uint32_t number);
    uint32_t count;
    SDL_AtomicInt next, *stopped;
} Work;

/* The same directions for all, evenly over a ball: corners beside each other see nearly the same, and nothing can be noisy. */
static void spread(float ways[DIRECTIONS][3])
{
    for (int i = 0; i < DIRECTIONS; i++) {
        const float up = 1 - (2 * (float)i + 1) / DIRECTIONS, side = sqrtf(1 - up * up), turn = (float)i * 2.39996323f;

        ways[i][0] = side * cosf(turn);
        ways[i][1] = up;
        ways[i][2] = side * sinf(turn);
    }
}

static void look_around(const Work *work, const float at[3], const float normal[3], Around *out)
{
    const float away = 0.15f;
    float all = 0, behind = 0, from[3];

    for (int k = 0; k < 3; k++)
        from[k] = at[k] + normal[k] * away;
    for (int i = 0; i < DIRECTIONS; i++) {
        const float weight = dot(work->ways[i], normal);
        RayHit hit;

        if (weight < 0.08f)
            continue;
        all += weight;
        if (!rays_meet(work->rays, from, work->ways[i], near_by, &hit))
            continue;
        /* Whoever sees the back of something stands in it, as the foot of a house does in the ground. */
        if (hit.from_behind) {
            behind += weight;
        } else {
            const float fades = 1 - hit.distance / near_by, much = weight * fades;

            out->closed += much;
            for (int k = 0; k < 3; k++)
                out->color[k] += much * work->land->triangles[hit.triangle].color[k];
        }
    }
    out->buried = behind > 0.3f * all;
    for (int k = 0; k < 3 && all > 0; k++)
        out->color[k] /= all;
    out->closed /= SDL_max(all, 1e-6f);
}

static float openness(const Around *around)
{
    return SDL_max(1 - darker * around->closed, 0.45f);
}

static void corner_job(Work *work, uint32_t number)
{
    if (work->same[number] == number)
        look_around(work, work->land->corners[number].at, work->land->corners[number].normal, &work->out[number]);
}

static int SDLCALL help(void *data)
{
    Work *work = data;

    for (int from; !SDL_GetAtomicInt(work->stopped) && (from = SDL_AddAtomicInt(&work->next, BATCH)) < (int)work->count;)
        for (uint32_t i = (uint32_t)from; i < SDL_min((uint32_t)from + BATCH, work->count); i++)
            work->job(work, i);
    return 0;
}

/* Every job once, on half of the processor's cores. */
static void run(Work *work, void (*job)(Work *work, uint32_t number), uint32_t count)
{
    enum { MOST_HELPERS = 5 };
    SDL_Thread *helpers[MOST_HELPERS] = { 0 };

    work->job = job;
    work->count = count;
    SDL_SetAtomicInt(&work->next, 0);
    for (int i = 0; i < SDL_clamp(SDL_GetNumLogicalCPUCores() / 2 - 1, 0, MOST_HELPERS); i++)
        helpers[i] = SDL_CreateThread(help, "light", work);
    help(work);
    for (int i = 0; i < MOST_HELPERS; i++)
        SDL_WaitThread(helpers[i], NULL);
}

/* Strips do not share corners, so most of them are there several times. */
static uint32_t *find_same(const Land *land)
{
    uint32_t size = 1, *table, *same = SDL_malloc(land->corner_count * sizeof *same);

    while (size < 2 * land->corner_count)
        size *= 2;
    table = SDL_malloc(size * sizeof *table);
    for (uint32_t i = 0; table && i < size; i++)
        table[i] = NOBODY;
    for (uint32_t i = 0; same && i < land->corner_count; i++) {
        enum { NUMBERS = 6 };
        uint32_t words[NUMBERS], at = 0;

        same[i] = i;
        memcpy(words, land->corners[i].at, 12);
        memcpy(words + 3, land->corners[i].normal, 12);
        for (int k = 0; k < NUMBERS; k++)
            at = (at ^ words[k]) * 0x9E3779B1u ^ at >> 15;
        for (at &= size - 1; table && table[at] != NOBODY; at = (at + 1) & (size - 1))
            if (!memcmp(land->corners[table[at]].at, land->corners[i].at, 12) && !memcmp(land->corners[table[at]].normal, land->corners[i].normal, 12)) {
                same[i] = table[at];
                break;
            }
        if (table && table[at] == NOBODY)
            table[at] = i;
    }
    SDL_free(table);
    return same;
}

static void all_around(Work *work)
{
    const Land *land = work->land;
    double kept = 0, counted = 0;

    work->same = find_same(land);
    work->out = SDL_calloc(land->corner_count, sizeof *work->out);
    if (!work->rays || !work->out || !work->same) {
        SDL_free(work->out);
        work->out = NULL;
        return;
    }
    run(work, corner_job, land->corner_count);
    for (uint32_t i = 0; i < land->corner_count; i++) {
        work->out[i] = work->out[work->same[i]];
        if (!work->out[i].buried) {
            kept += openness(&work->out[i]);
            counted++;
        }
    }
    /* What is open gets a part of what the corners lose. All of it would bleach a meadow. */
    work->lift = 1 + 0.4f * (counted > 0 ? (float)(counted / kept) - 1 : 0);
}

/* ---- the ground ---- */

/* Every triangle one can stand on, each texel whose middle it covers. Two floors closer than this are one. */
static const float one_floor = 0.6f, steepest = 0.5f;

static bool is_ground(const LandTriangle *triangle, float normal[3])
{
    float size, side = 0;

    for (int k = 0; k < 3; k++) {
        const int i = (k + 1) % 3, j = (k + 2) % 3;

        normal[k] = (triangle->at[1][i] - triangle->at[0][i]) * (triangle->at[2][j] - triangle->at[0][j])
                    - (triangle->at[1][j] - triangle->at[0][j]) * (triangle->at[2][i] - triangle->at[0][i]);
        side += normal[k] * triangle->outside[k];
    }
    size = sqrtf(dot(normal, normal)) * (side < 0 ? -1 : 1);
    for (int k = 0; k < 3 && size; k++)
        normal[k] /= size;
    return size && !triangle->mask && normal[1] > steepest;
}

static void lay(Ground *ground, const LandTriangle *triangle)
{
    const float (*p)[3] = triangle->at;
    const float area = (p[1][0] - p[0][0]) * (p[2][2] - p[0][2]) - (p[2][0] - p[0][0]) * (p[1][2] - p[0][2]);
    const float left = SDL_min(p[0][0], SDL_min(p[1][0], p[2][0])), right = SDL_max(p[0][0], SDL_max(p[1][0], p[2][0]));
    const float top = SDL_min(p[0][2], SDL_min(p[1][2], p[2][2])), bottom = SDL_max(p[0][2], SDL_max(p[1][2], p[2][2]));
    const float inside = -0.001f;

    if (fabsf(area) < 1e-6f)
        return;
    for (int row = (int)ceilf((top - ground->z) / ground->texel - 0.5f); row <= (int)floorf((bottom - ground->z) / ground->texel - 0.5f); row++)
        for (int column = (int)ceilf((left - ground->x) / ground->texel - 0.5f); column <= (int)floorf((right - ground->x) / ground->texel - 0.5f); column++) {
            const float x = ground->x + ((float)column + 0.5f) * ground->texel, z = ground->z + ((float)row + 0.5f) * ground->texel;
            const float g = ((x - p[0][0]) * (p[2][2] - p[0][2]) - (p[2][0] - p[0][0]) * (z - p[0][2])) / area;
            const float h = ((p[1][0] - p[0][0]) * (z - p[0][2]) - (x - p[0][0]) * (p[1][2] - p[0][2])) / area;
            const float y = p[0][1] + g * (p[1][1] - p[0][1]) + h * (p[2][1] - p[0][1]);
            const uint16_t height = (uint16_t)SDL_clamp((y - ground->low) / ground->span * 65535, 2.0f, 65535.0f);
            uint16_t *floors;

            if (g < inside || h < inside || g + h > 1 - inside || row < 0 || column < 0 || row >= (int)ground->height || column >= (int)ground->width)
                continue;
            floors = ground->heights[(size_t)row * ground->width + (size_t)column];
            for (int i = 0; i < FLOORS; i++) {
                if (floors[i] && fabsf((float)floors[i] - (float)height) * ground->span / 65535 > one_floor)
                    continue;
                floors[i] = SDL_max(floors[i], height);
                break;
            }
        }
}

static void ground_job(Work *work, uint32_t number)
{
    Ground *ground = work->ground;
    const float up[3] = { 0, 1, 0 };

    for (int i = 0; i < FLOORS && ground->heights[number][i]; i++) {
        const float at[3] = { ground->x + ((float)(number % ground->width) + 0.5f) * ground->texel,
                              ground->low + (float)ground->heights[number][i] / 65535 * ground->span,
                              ground->z + ((float)(number / ground->width) + 0.5f) * ground->texel };
        Around around = { 0 };

        look_around(work, at, up, &around);
        /* 0 is under a rock, and nobody knows. */
        ground->open[number][i] = around.buried ? 0 : (uint8_t)lroundf(SDL_clamp(128 * work->lift * openness(&around), 1.0f, 255.0f));
    }
}

/* The mean of a floor and what goes on from it, for a soft edge. Whoever lies under a rock takes all of it from there. */
static void soften(Work *work, uint32_t number)
{
    Ground *ground = work->ground;
    const uint8_t (*open)[FLOORS] = (const uint8_t (*)[FLOORS])work->out;
    const int x = (int)(number % ground->width), z = (int)(number / ground->width);
    const float close = 1.2f * ground->texel / ground->span * 65535;

    for (int i = 0; i < FLOORS && ground->heights[number][i]; i++) {
        float sum = 0, all = 0;

        for (int j = 0; j < 9; j++) {
            const int column = x + j % 3 - 1, row = z + j / 3 - 1;
            const float weight = (column == x ? 2.0f : 1.0f) * (row == z ? 2.0f : 1.0f);
            const size_t at = (size_t)row * ground->width + (size_t)column;

            if (column < 0 || row < 0 || column >= (int)ground->width || row >= (int)ground->height)
                continue;
            for (int k = 0; k < FLOORS && ground->heights[at][k]; k++)
                if (open[at][k] && fabsf((float)ground->heights[at][k] - (float)ground->heights[number][i]) < close) {
                    sum += weight * open[at][k];
                    all += weight;
                }
        }
        ground->open[number][i] = all > 0 ? (uint8_t)lroundf(sum / all) : 0;
    }
}

static void mark_even(Work *work, uint32_t number)
{
    Ground *ground = work->ground;
    const uint32_t x = number % ground->width, z = number / ground->width, next[4] = { number, number + 1, number + ground->width, number + ground->width + 1 };
    uint16_t low = 65535, high = 0;

    ground->heights[number][0] &= 0xFFFE;
    if (x + 1 >= ground->width || z + 1 >= ground->height)
        return;
    for (int i = 0; i < 4; i++) {
        const uint16_t here = ground->heights[next[i]][0] & 0xFFFE;

        if (!here || ground->heights[next[i]][1] || !ground->open[next[i]][0])
            return;
        low = SDL_min(low, here);
        high = SDL_max(high, here);
    }
    if ((float)(high - low) * ground->span / 65535 < 0.8f)
        ground->heights[number][0] |= 1;
}

static void make_ground(Work *work)
{
    enum { WIDEST = 4096, MOST_PLACES = 350000 };
    const Land *land = work->land;
    Ground *ground = work->ground;
    float low[3] = { 1e9f, 1e9f, 1e9f }, high[3] = { -1e9f, -1e9f, -1e9f }, normal[3], area = 0;
    uint8_t (*before)[FLOORS];
    Around *corners = work->out;
    size_t count;

    for (uint32_t i = 0; i < land->triangle_count; i++) {
        const LandTriangle *triangle = &land->triangles[i];

        if (!is_ground(triangle, normal))
            continue;
        area += 0.5f * fabsf((triangle->at[1][0] - triangle->at[0][0]) * (triangle->at[2][2] - triangle->at[0][2])
                             - (triangle->at[2][0] - triangle->at[0][0]) * (triangle->at[1][2] - triangle->at[0][2]));
        for (int j = 0; j < 9; j++) {
            low[j % 3] = SDL_min(low[j % 3], triangle->at[j / 3][j % 3]);
            high[j % 3] = SDL_max(high[j % 3], triangle->at[j / 3][j % 3]);
        }
    }
    if (area < 1)
        return;
    ground->texel = SDL_max(SDL_max(1.0f, sqrtf(area / MOST_PLACES)), SDL_max(high[0] - low[0], high[2] - low[2]) / (WIDEST - 4));
    ground->x = low[0] - ground->texel;
    ground->z = low[2] - ground->texel;
    ground->low = low[1] - 1;
    ground->span = high[1] - low[1] + 2;
    ground->width = (uint32_t)((high[0] - low[0]) / ground->texel) + 3;
    ground->height = (uint32_t)((high[2] - low[2]) / ground->texel) + 3;
    count = (size_t)ground->width * ground->height;
    ground->heights = SDL_calloc(count, sizeof *ground->heights);
    ground->open = SDL_calloc(count, sizeof *ground->open);
    before = SDL_malloc(count * sizeof *before);
    if (ground->heights && ground->open && before) {
        for (uint32_t i = 0; i < land->triangle_count; i++)
            if (is_ground(&land->triangles[i], normal))
                lay(ground, &land->triangles[i]);
        run(work, ground_job, (uint32_t)count);
        work->out = (Around *)before;
        for (int i = 0; i < 2; i++) {
            memcpy(before, ground->open, count * sizeof *before);
            run(work, soften, (uint32_t)count);
        }
        run(work, mark_even, (uint32_t)count);
        work->out = corners;
    } else {
        SDL_free(ground->heights);
        SDL_free(ground->open);
        memset(ground, 0, sizeof *ground);
    }
    SDL_free(before);
}

/* ---- into the paint ---- */

static float brightness(const float color[3])
{
    return 0.3f * color[0] + 0.59f * color[1] + 0.11f * color[2];
}

/* The colour from around changes the tone of a corner and not how bright it is: that is for its openness alone, or the two would
 * cancel each other out. So as much of the paint goes as comes. */
static void tint(const LandCorner *corner, const Around *around, uint8_t tone[3])
{
    const float paint[3] = { (float)(corner->color >> 16 & 0xFF) / 128, (float)(corner->color >> 8 & 0xFF) / 128, (float)(corner->color & 0xFF) / 128 };
    const float bright = SDL_max(brightness(paint), 0.02f), grey = brightness(around->color), strongest = 0.5f;
    float comes[3], share, light;

    for (int k = 0; k < 3; k++)
        comes[k] = SDL_max(grey + (around->color[k] - grey) * 1.25f, 0.0f) * colored;
    share = SDL_min(strongest * bright / SDL_max(brightness(comes), 1e-4f), 1.0f);
    light = brightness(comes) * share / bright;
    for (int k = 0; k < 3; k++)
        tone[k] = (uint8_t)lroundf(SDL_clamp(TONE_ONE * (1 - light + comes[k] * share / SDL_max(paint[k], 0.02f)), 0.0f, 255.0f));
}

static void paint(Bounce *bounce, const Land *land, SDL_AtomicInt *stopped)
{
    Work work = { .land = land, .rays = rays_make(land), .ground = &bounce->ground, .stopped = stopped };

    spread(work.ways);
    all_around(&work);
    for (uint32_t i = 0; i < land->corner_count; i++) {
        const LandCorner *corner = &land->corners[i];
        BounceCorner *to = &bounce->paint[i];
        float lava[3] = { 0 }, from[3] = { 0 };

        *to = (BounceCorner){ { TONE_ONE, TONE_ONE, TONE_ONE }, OPEN_ONE, { 0 }, 0 };
        if (corner->glows)
            continue;
        if (bounce->sources.count)
            receive(bounce, corner->at, corner->normal, lava, from);
        if (work.out && !work.out[i].buried) {
            to->open = (uint8_t)lroundf(SDL_clamp(OPEN_ONE * work.lift * openness(&work.out[i]), 0.0f, 255.0f));
            tint(corner, &work.out[i], to->tone);
        }
        for (int k = 0; k < 3; k++)
            to->lava[k] = (uint8_t)lroundf(LAVA_ONE * 1.17f * (1 - expf(-lava[k] / 1.17f)));
    }
    if (work.out)
        make_ground(&work);
    rays_free(work.rays);
    SDL_free(work.same);
    SDL_free(work.out);
}

Bounce *bounce_make(const Land *land, SDL_AtomicInt *stopped)
{
    Bounce *bounce = land->corner_count ? SDL_calloc(1, sizeof *bounce) : NULL;
    const Uint64 start = SDL_GetTicksNS();
    float area = 0;

    if (!bounce)
        return NULL;
    bounce->paint = SDL_calloc(land->corner_count, sizeof *bounce->paint);
    if (!bounce->paint) {
        bounce_free(bounce);
        return NULL;
    }
    for (uint32_t i = 0; i < land->glow_count; i++)
        cut(&bounce->sources, land->glows[i].at[0], land->glows[i].at[1], land->glows[i].at[2], land->glows[i].color, 0);
    for (uint32_t i = 0; i < BUCKETS; i++)
        bounce->buckets[i] = NOBODY;
    for (uint32_t i = 0; i < bounce->sources.count; i++) {
        Source *source = &bounce->sources.list[i];
        uint32_t *bucket = &bounce->buckets[bucket_of((int)floorf(source->at[0] / column), (int)floorf(source->at[2] / column))];

        area += source->area;
        source->next = *bucket;
        *bucket = i;
    }
    paint(bounce, land, stopped);
    if (SDL_GetAtomicInt(stopped)) {
        bounce_free(bounce);
        return NULL;
    }
    if (getenv("HT_LIGHTS"))
        fprintf(stderr, "[LIGHT] 0x%08X: %u corners after %.0f ms, %.0f square units of lava in %u pieces, ground %u x %u of %.2f units\n",
                land->level, land->corner_count, (double)(SDL_GetTicksNS() - start) / 1e6, (double)area, bounce->sources.count, bounce->ground.width,
                bounce->ground.height, (double)bounce->ground.texel);
    return bounce;
}

void bounce_free(Bounce *bounce)
{
    if (!bounce)
        return;
    SDL_free(bounce->sources.list);
    SDL_free(bounce->paint);
    SDL_free(bounce->ground.heights);
    SDL_free(bounce->ground.open);
    SDL_free(bounce);
}

const BounceCorner *bounce_paint(const Bounce *bounce)
{
    return bounce->paint;
}

const Ground *bounce_ground(const Bounce *bounce)
{
    return bounce->ground.heights ? &bounce->ground : NULL;
}

void bounce_at(const Bounce *bounce, const float at[3], float light[3], float from[3])
{
    receive(bounce, at, NULL, light, from);
}
