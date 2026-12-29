#include "sun_map.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_thread.h>

enum { MOST = 8192 };
static const float finest = 0.08f;

static float dot(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static bool solid(const LandMask *mask, float u, float v)
{
    const uint32_t x = (uint32_t)(int)floorf((u - floorf(u)) * (float)mask->width), y = (uint32_t)(int)floorf((v - floorf(v)) * (float)mask->height);

    return mask->solid[SDL_min(y, mask->height - 1) * mask->width + SDL_min(x, mask->width - 1)];
}

/* Jobs 0 to `count` - 1, each once, on half of the processor's cores. */
typedef struct { void (*job)(void *data, int number); void *data; int count; SDL_AtomicInt next; } Jobs;

static int SDLCALL help(void *data)
{
    Jobs *jobs = data;

    for (int i; (i = SDL_AddAtomicInt(&jobs->next, 1)) < jobs->count;)
        jobs->job(jobs->data, i);
    return 0;
}

static void run(void (*job)(void *data, int number), void *data, int count)
{
    enum { MOST_HELPERS = 5 };
    Jobs jobs = { job, data, count, { 0 } };
    SDL_Thread *helpers[MOST_HELPERS] = { 0 };

    for (int i = 0; i < SDL_clamp(SDL_GetNumLogicalCPUCores() / 2 - 1, 0, MOST_HELPERS); i++)
        helpers[i] = SDL_CreateThread(help, "sun", &jobs);
    help(&jobs);
    for (int i = 0; i < MOST_HELPERS; i++)
        SDL_WaitThread(helpers[i], NULL);
}

/* Corners as texel across, texel down and nearness. Only the lines from `first` to `last`. */
static void fill(SunMap *map, const LandTriangle *triangle, const LandMask *mask, float c[3][3], int first, int last)
{
    const float area = (c[1][0] - c[0][0]) * (c[2][1] - c[0][1]) - (c[2][0] - c[0][0]) * (c[1][1] - c[0][1]);
    const int top = SDL_max(first, (int)ceilf(SDL_min(c[0][1], SDL_min(c[1][1], c[2][1])) - 0.5f));
    const int bottom = SDL_min(last, (int)floorf(SDL_max(c[0][1], SDL_max(c[1][1], c[2][1])) - 0.5f));

    if (fabsf(area) < 1e-8f)
        return;
    for (int y = top; y <= bottom; y++) {
        const float line = (float)y + 0.5f;
        float left = 1e9f, right = -1e9f;
        int from, to;

        for (int i = 0; i < 3; i++) {
            const float *a = c[i], *b = c[(i + 1) % 3];

            if ((a[1] <= line) != (b[1] <= line)) {
                const float x = a[0] + (b[0] - a[0]) * (line - a[1]) / (b[1] - a[1]);

                left = SDL_min(left, x);
                right = SDL_max(right, x);
            }
        }
        from = SDL_max(0, (int)ceilf(left - 0.5f));
        to = SDL_min((int)map->width - 1, (int)ceilf(right - 0.5f) - 1);
        for (int x = from; x <= to; x++) {
            const float at = (float)x + 0.5f;
            const float g = ((at - c[0][0]) * (c[2][1] - c[0][1]) - (c[2][0] - c[0][0]) * (line - c[0][1])) / area;
            const float h = ((c[1][0] - c[0][0]) * (line - c[0][1]) - (at - c[0][0]) * (c[1][1] - c[0][1])) / area;
            const uint16_t nearness = (uint16_t)SDL_clamp(c[0][2] + g * (c[1][2] - c[0][2]) + h * (c[2][2] - c[0][2]), 1.0f, 65535.0f);
            uint16_t *texel = &map->nearness[(size_t)y * map->width + (size_t)x];

            if (nearness > *texel
                && (!mask || solid(mask, triangle->on[0][0] + g * (triangle->on[1][0] - triangle->on[0][0]) + h * (triangle->on[2][0] - triangle->on[0][0]),
                                   triangle->on[0][1] + g * (triangle->on[1][1] - triangle->on[0][1]) + h * (triangle->on[2][1] - triangle->on[0][1]))))
                *texel = nearness;
        }
    }
}

/* An empty map for light from there, with texels no finer than `finest`. */
static bool begin(const Land *land, float direction, float height, float texel, SunMap *map)
{
    const float a = direction * SDL_PI_F / 180, h = height * SDL_PI_F / 180;
    const float axes[3][3] = { { -sinf(a), 0, cosf(a) }, { -sinf(h) * cosf(a), cosf(h), -sinf(h) * sinf(a) }, { cosf(h) * cosf(a), sinf(h), cosf(h) * sinf(a) } };
    float low[3] = { 1e9f, 1e9f, 1e9f }, high[3] = { -1e9f, -1e9f, -1e9f };
    const float border = 4;

    memset(map, 0, sizeof *map);
    for (uint32_t i = 0; i < land->corner_count; i++)
        for (int j = 0; j < 3; j++) {
            const float at = dot(land->corners[i].at, axes[j]);

            low[j] = SDL_min(low[j], at);
            high[j] = SDL_max(high[j], at);
        }
    if (!land->corner_count)
        return false;
    map->texel = SDL_max(texel, SDL_max(high[0] - low[0], high[1] - low[1]) / (MOST - 2 * border));
    map->span = high[2] - low[2] + 1;
    map->width = (uint32_t)((high[0] - low[0]) / map->texel + 2 * border);
    map->height = (uint32_t)((high[1] - low[1]) / map->texel + 2 * border);
    for (int i = 0; i < 3; i++) {
        map->across[i] = axes[0][i] / map->texel;
        map->down[i] = axes[1][i] / map->texel;
        map->toward[i] = axes[2][i] / map->span;
        map->direction[i] = axes[2][i];
    }
    map->across[3] = border - low[0] / map->texel;
    map->down[3] = border - low[1] / map->texel;
    map->toward[3] = -low[2] / map->span;
    map->nearness = SDL_calloc((size_t)map->width * map->height, sizeof *map->nearness);
    return map->nearness != NULL;
}

static void draw(const Land *land, SunMap *map, int first, int last)
{
    for (uint32_t i = 0; i < land->triangle_count; i++) {
        const LandTriangle *triangle = &land->triangles[i];
        float corners[3][3];

        for (int k = 0; k < 3; k++) {
            corners[k][0] = dot(triangle->at[k], map->across) + map->across[3];
            corners[k][1] = dot(triangle->at[k], map->down) + map->down[3];
            corners[k][2] = (dot(triangle->at[k], map->toward) + map->toward[3]) * 65535;
        }
        fill(map, triangle, triangle->mask ? &land->masks[triangle->mask - 1] : NULL, corners, first, last);
    }
}

enum { BANDS = 24 };
typedef struct { const Land *land; SunMap *map; } Drawing;

static void draw_band(void *data, int number)
{
    const Drawing *drawing = data;
    const int height = (int)drawing->map->height;

    draw(drawing->land, drawing->map, height * number / BANDS, height * (number + 1) / BANDS - 1);
}

typedef struct { SunMap *map; uint8_t *even, *bare; size_t row; } Evenness;

/* Finds where the surface goes on as it is, into a bit for each texel. */
static void look_for_edges(void *data, int number)
{
    const Evenness *work = data;
    const SunMap *map = work->map;
    const int width = (int)map->width, height = (int)map->height, first = height * number / BANDS, last = height * (number + 1) / BANDS - 1;
    const int most = SDL_max(2, (int)(0.4f * map->texel / map->span * 65535));
    int *seen = SDL_malloc((size_t)width * sizeof *seen);

    for (int x = 0; seen && x < width; x++)
        seen[x] = -height;
    for (int y = first - SUN_MAP_REACH; seen && y <= last + SUN_MAP_REACH; y++) {
        const uint16_t *line = map->nearness + (size_t)SDL_clamp(y, 1, height - 2) * map->width, *above = line - width, *below = line + width;
        const int to = y - SUN_MAP_REACH;
        int until = -1;

        if (y >= 0 && y < height)
            for (int x = 1; x < width - 1; x++)
                if (abs(line[x - 1] - 2 * line[x] + line[x + 1]) > most || abs(above[x] - 2 * line[x] + below[x]) > most) {
                    for (int k = SDL_max(until + 1, x - SUN_MAP_REACH); k <= SDL_min(width - 1, x + SUN_MAP_REACH); k++)
                        seen[k] = y;
                    until = x + SUN_MAP_REACH;
                }
        for (int x = 0; to >= first && to <= last && x < width; x++)
            if (seen[x] < to - SUN_MAP_REACH)
                work->even[(size_t)to * work->row + (size_t)x / 8] |= (uint8_t)(1 << x % 8);
    }
    SDL_free(seen);
}

/* The smaller of two steps, 0 where they go against each other: how the surface goes on beside an edge. */
static int step_on(int before, int after)
{
    return (before < 0) != (after < 0) ? 0 : abs(before) < abs(after) ? before : after;
}

static bool is_bare(const SunMap *map, size_t x, size_t y, int most)
{
    enum { AROUND_IT = SUN_MAP_REACH - 1 };
    const uint16_t *at = &map->nearness[y * map->width + x];
    const int width = (int)map->width, here = *at;
    const int across = step_on(here - at[-1], at[1] - here), down = step_on(here - at[-width], at[width] - here);

    for (int j = -AROUND_IT; j <= AROUND_IT; j++)
        for (int i = -AROUND_IT; i <= AROUND_IT; i++)
            if (at[j * width + i] > here + across * i + down * j + most)
                return false;
    return true;
}

static void look_for_bare(void *data, int number)
{
    const Evenness *work = data;
    const SunMap *map = work->map;
    const size_t height = map->height, from = height * (size_t)number / BANDS, to = height * (size_t)(number + 1) / BANDS;
    const int most = (int)(map->texel / map->span * 65535);

    for (size_t y = SDL_max(from, SUN_MAP_REACH); y < SDL_min(to, height - SUN_MAP_REACH); y++)
        for (size_t x = SUN_MAP_REACH; x < map->width - SUN_MAP_REACH; x++)
            if (map->nearness[y * map->width + x] && !(work->even[y * work->row + x / 8] >> x % 8 & 1) && is_bare(map, x, y, most))
                work->bare[y * work->row + x / 8] |= (uint8_t)(1 << x % 8);
}

static void mark(void *data, int number)
{
    const Evenness *work = data;
    const size_t height = work->map->height;

    for (size_t y = height * (size_t)number / BANDS; y < height * (size_t)(number + 1) / BANDS; y++)
        for (size_t x = 0; x < work->map->width; x++) {
            uint16_t *texel = &work->map->nearness[y * work->map->width + x];
            const size_t at = y * work->row + x / 8;

            *texel = (uint16_t)((*texel & ~3) | (work->even[at] >> x % 8 & 1) | (work->bare[at] >> x % 8 & 1) << 1);
        }
}

bool sun_map_make(const Land *land, float direction, float height, SunMap *map)
{
    Drawing drawing = { land, map };
    Evenness even;
    bool made;

    if (!begin(land, direction, height, finest, map))
        return false;
    run(draw_band, &drawing, BANDS);
    even = (Evenness){ .map = map, .row = map->width / 8 + 1 };
    even.even = SDL_calloc(map->height, even.row);
    even.bare = SDL_calloc(map->height, even.row);
    made = even.even && even.bare;
    if (made) {
        run(look_for_edges, &even, BANDS);
        run(look_for_bare, &even, BANDS);
        run(mark, &even, BANDS);
    }
    SDL_free(even.even);
    SDL_free(even.bare);
    return made;
}

enum { AROUND = 8, HIGH = 3 };
typedef struct { const Land *land; uint8_t *seen[AROUND * HIGH]; } Sky;

/* Whether each corner sees the sky in one direction. */
static void look_up(void *data, int number)
{
    static const float heights[HIGH] = { 25, 50, 78 }, coarse = 0.7f, away = 0.5f;
    Sky *sky = data;
    const Land *land = sky->land;
    uint8_t *seen = SDL_calloc(land->corner_count, 1);
    SunMap map;

    if (!seen || !begin(land, 360.0f / AROUND * ((float)(number / HIGH) + (float)(number % HIGH) / HIGH), heights[number % HIGH], coarse, &map)) {
        SDL_free(seen);
        return;
    }
    draw(land, &map, 0, (int)map.height - 1);
    for (uint32_t k = 0; k < land->corner_count; k++) {
        const LandCorner *corner = &land->corners[k];
        float from[3];
        int x, y;

        for (int j = 0; j < 3; j++)
            from[j] = corner->at[j] + corner->normal[j] * away + map.direction[j] * 2 * map.texel;
        x = SDL_clamp((int)(dot(from, map.across) + map.across[3]), 0, (int)map.width - 1);
        y = SDL_clamp((int)(dot(from, map.down) + map.down[3]), 0, (int)map.height - 1);
        seen[k] = (dot(from, map.toward) + map.toward[3]) * 65535 >= map.nearness[(size_t)y * map.width + (size_t)x];
    }
    sun_map_free(&map);
    sky->seen[number] = seen;
}

uint8_t (*sun_map_corners(const Land *land))[4]
{
    uint8_t (*out)[4] = SDL_calloc(land->corner_count, sizeof *out);
    Sky sky = { .land = land };

    run(look_up, &sky, AROUND * HIGH);
    for (uint32_t k = 0; out && k < land->corner_count; k++) {
        int seen = 0;

        for (int i = 0; i < AROUND * HIGH; i++)
            seen += sky.seen[i] ? sky.seen[i][k] : 0;
        for (int j = 0; j < 3; j++)
            out[k][j] = (uint8_t)lroundf(127.5f + 127.5f * land->corners[k].normal[j]);
        out[k][3] = land->corners[k].sky ? (uint8_t)(seen * 255 / (AROUND * HIGH)) : 0;
    }
    for (int i = 0; i < AROUND * HIGH; i++)
        SDL_free(sky.seen[i]);
    return out;
}

SunShare sun_map_share(const Land *land, const SunMap *map, const uint8_t (*corners)[4])
{
    enum { STEPS = 256, OPEN = 50 };
    uint32_t counts[STEPS] = { 0 }, all = 0, below = 0;
    SunShare share = { 1, 0 };

    for (uint32_t i = 0; i < land->corner_count; i++) {
        const LandCorner *corner = &land->corners[i];
        const float facing = dot(corner->normal, map->direction);
        float from[3];
        size_t x, y;

        if (corners[i][3] < OPEN)
            continue;
        counts[((corner->color >> 16 & 0xFF) * 77 + (corner->color >> 8 & 0xFF) * 151 + (corner->color & 0xFF) * 28) >> 8]++;
        all++;
        for (int j = 0; j < 3; j++)
            from[j] = corner->at[j] + corner->normal[j] * 0.1f + map->direction[j] * 0.2f;
        x = (size_t)(dot(from, map->across) + map->across[3]);
        y = (size_t)(dot(from, map->down) + map->down[3]);
        if (facing > 0 && x < map->width && y < map->height && (dot(from, map->toward) + map->toward[3]) * 65535 >= map->nearness[y * map->width + x])
            share.lit += SDL_min(1.0f, facing / 0.6f);
    }
    share.lit /= (float)SDL_max(all, 1u);
    for (int i = 0; i < STEPS; i++)
        if ((below += counts[i]) * 2 > all) {
            share.brightness = (float)i / 128;
            break;
        }
    return share;
}

void sun_map_free(SunMap *map)
{
    SDL_free(map->nearness);
    memset(map, 0, sizeof *map);
}
