#include "shore.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL_stdinc.h>

enum { MOST = 4096, HEIGHTS = 64, AROUND = 4 };
static const float nowhere = -1e9f, finest = 0.5f;

typedef struct { int width, height; float x, z, texel, *surface, *ground, *away, *falls; } Grid;

/* Calls for every texel whose middle lies in the triangle, with the height there. */
static void fill(Grid *grid, const float *const at[3], bool ground)
{
    const float d = (at[1][2] - at[2][2]) * (at[0][0] - at[2][0]) + (at[2][0] - at[1][0]) * (at[0][2] - at[2][2]);
    float low[2], high[2];
    int from[2], to[2];

    if (fabsf(d) < 1e-9f)
        return;
    for (int k = 0; k < 2; k++) {
        const float begin = k ? grid->z : grid->x;

        low[k] = SDL_min(SDL_min(at[0][2 * k], at[1][2 * k]), at[2][2 * k]);
        high[k] = SDL_max(SDL_max(at[0][2 * k], at[1][2 * k]), at[2][2 * k]);
        from[k] = (int)SDL_max(floorf((low[k] - begin) / grid->texel), 0.0f);
        to[k] = (int)SDL_min(ceilf((high[k] - begin) / grid->texel), (float)(k ? grid->height : grid->width) - 1);
    }
    for (int row = from[1]; row <= to[1]; row++)
        for (int column = from[0]; column <= to[0]; column++) {
            const float x = grid->x + ((float)column + 0.5f) * grid->texel - at[2][0], z = grid->z + ((float)row + 0.5f) * grid->texel - at[2][2];
            const float u = ((at[1][2] - at[2][2]) * x + (at[2][0] - at[1][0]) * z) / d, v = ((at[2][2] - at[0][2]) * x + (at[0][0] - at[2][0]) * z) / d;
            const float y = u * at[0][1] + v * at[1][1] + (1 - u - v) * at[2][1];
            const size_t texel = (size_t)row * (size_t)grid->width + (size_t)column;

            if (u < -1e-5f || v < -1e-5f || u + v > 1 + 1e-5f)
                continue;
            if (!ground)
                grid->surface[texel] = SDL_max(grid->surface[texel], y);
            else if (y < grid->surface[texel] + 1)
                grid->ground[texel] = SDL_max(grid->ground[texel], y);
        }
}

/* The surface goes on below the shore, or its depth would end with a step there. */
static void widen(Grid *grid)
{
    float *next = SDL_malloc((size_t)grid->width * (size_t)grid->height * sizeof *next);

    for (int pass = 0; next && pass < AROUND; pass++) {
        memcpy(next, grid->surface, (size_t)grid->width * (size_t)grid->height * sizeof *next);
        for (int row = 1; row + 1 < grid->height; row++)
            for (int column = 1; column + 1 < grid->width; column++) {
                float *const here = &grid->surface[(size_t)row * (size_t)grid->width + (size_t)column];

                if (*here == nowhere)
                    next[here - grid->surface] = SDL_max(SDL_max(here[-1], here[1]), SDL_max(here[-grid->width], here[grid->width]));
            }
        memcpy(grid->surface, next, (size_t)grid->width * (size_t)grid->height * sizeof *next);
    }
    SDL_free(next);
}

/* Writes down how far each texel nearby is from a piece of the shore. */
static void add_line(Grid *grid, float *away, float wide, const float a[2], const float b[2], float height)
{
    const float along[2] = { b[0] - a[0], b[1] - a[1] }, square = along[0] * along[0] + along[1] * along[1];
    int from[2], to[2];

    for (int k = 0; k < 2; k++) {
        const float begin = k ? grid->z : grid->x;

        from[k] = (int)SDL_max((SDL_min(a[k], b[k]) - wide - begin) / grid->texel, 0.0f);
        to[k] = (int)SDL_min((SDL_max(a[k], b[k]) + wide - begin) / grid->texel, (float)(k ? grid->height : grid->width) - 1);
    }
    for (int row = from[1]; row <= to[1]; row++)
        for (int column = from[0]; column <= to[0]; column++) {
            const size_t texel = (size_t)row * (size_t)grid->width + (size_t)column;
            const float x = grid->x + ((float)column + 0.5f) * grid->texel - a[0], z = grid->z + ((float)row + 0.5f) * grid->texel - a[1];
            const float t = square > 0 ? SDL_clamp((x * along[0] + z * along[1]) / square, 0.0f, 1.0f) : 0;

            if (fabsf(grid->surface[texel] - height) < 0.3f)
                away[texel] = SDL_min(away[texel], hypotf(x - t * along[0], z - t * along[1]));
        }
}

/* The heights the water of a level has. */
static int find_heights(const Land *land, float heights[HEIGHTS])
{
    int count = 0;

    for (uint32_t i = 0; i < land->sheet_count && count < HEIGHTS; i++) {
        const LandSheet *sheet = &land->sheets[i];
        const float y = land->corners[sheet->corner[0]].at[1];
        int known = 0;

        if (land->masks[sheet->picture].water == NO_WATER || land->masks[sheet->picture].water > WATER_BROOK)
            continue;
        while (known < count && fabsf(heights[known] - y) > 0.2f)
            known++;
        if (known == count)
            heights[count++] = y;
    }
    return count;
}

static void add_lines(Grid *grid, const Land *land)
{
    /* A waterfall can end a little above the water. */
    const float gap = 0.6f;
    float heights[HEIGHTS];
    const int count = find_heights(land, heights);

    for (uint32_t i = 0; i < land->triangle_count; i++) {
        const LandTriangle *triangle = &land->triangles[i];
        const float low = SDL_min(SDL_min(triangle->at[0][1], triangle->at[1][1]), triangle->at[2][1]);
        const float high = SDL_max(SDL_max(triangle->at[0][1], triangle->at[1][1]), triangle->at[2][1]);

        for (int k = 0; k < count && !triangle->water && !triangle->mask; k++) {
            float ends[3][2];
            int found = 0;

            if (heights[k] <= low || heights[k] >= high)
                continue;
            for (int e = 0; e < 3; e++) {
                const float *a = triangle->at[e], *b = triangle->at[(e + 1) % 3];

                if ((a[1] < heights[k]) == (b[1] < heights[k]))
                    continue;
                for (int j = 0; j < 2; j++)
                    ends[found][j] = a[2 * j] + (b[2 * j] - a[2 * j]) * (heights[k] - a[1]) / (b[1] - a[1]);
                found++;
            }
            if (found == 2)
                add_line(grid, grid->away, SHORE_WIDE, ends[0], ends[1], heights[k]);
        }
    }
    for (uint32_t i = 0; i < land->fall_count; i++) {
        const LandFall *fall = &land->falls[i];
        const float low = SDL_min(SDL_min(fall->at[0][1], fall->at[1][1]), fall->at[2][1]), high = SDL_max(SDL_max(fall->at[0][1], fall->at[1][1]), fall->at[2][1]);

        /* The same picture also flows along the ground. */
        for (int e = 0; e < 3 && high - low > 1; e++) {
            const float *a = fall->at[e], *b = fall->at[(e + 1) % 3];

            for (int k = 0; k < count; k++)
                if (SDL_min(a[1], b[1]) < heights[k] + gap && SDL_max(a[1], b[1]) < heights[k] + 2 * gap && SDL_max(a[1], b[1]) > heights[k] - 6)
                    add_line(grid, grid->falls, SHORE_CHURNS, (const float[2]){ a[0], a[2] }, (const float[2]){ b[0], b[2] }, heights[k]);
        }
    }
}

static bool is_water(const Land *land, const LandSheet *sheet)
{
    const WaterKind kind = land->masks[sheet->picture].water;

    return kind != NO_WATER && kind <= WATER_BROOK;
}

/* Where there is water, but not farther from the land than a little. */
static bool measure(const Land *land, Grid *grid)
{
    float low[2][2] = { { 1e9f, 1e9f }, { 1e9f, 1e9f } }, high[2][2] = { { -1e9f, -1e9f }, { -1e9f, -1e9f } }, size;

    for (uint32_t i = 0; i < land->sheet_count; i++) {
        const int which = is_water(land, &land->sheets[i]);

        for (int k = 0; k < 6; k++) {
            const float at = land->corners[land->sheets[i].corner[k / 2]].at[k % 2 * 2];

            low[which][k % 2] = SDL_min(low[which][k % 2], at);
            high[which][k % 2] = SDL_max(high[which][k % 2], at);
        }
    }
    for (int k = 0; k < 2; k++) {
        low[1][k] = SDL_max(low[1][k], low[0][k] - 8);
        high[1][k] = SDL_min(high[1][k], high[0][k] + 8);
        if (low[1][k] >= high[1][k])
            return false;
    }
    size = SDL_max(high[1][0] - low[1][0], high[1][1] - low[1][1]);
    grid->texel = SDL_max(finest, size / MOST);
    grid->x = low[1][0];
    grid->z = low[1][1];
    grid->width = (int)((high[1][0] - low[1][0]) / grid->texel) + 1;
    grid->height = (int)((high[1][1] - low[1][1]) / grid->texel) + 1;
    return true;
}

static uint8_t byte(float value)
{
    return (uint8_t)(SDL_clamp(value, 0.0f, 1.0f) * 255 + 0.5f);
}

Shore *shore_make(const Land *land)
{
    Grid grid = { 0 };
    Shore *shore = NULL;
    size_t count;

    if (!measure(land, &grid))
        return NULL;
    count = (size_t)grid.width * (size_t)grid.height;
    grid.surface = SDL_malloc(4 * count * sizeof *grid.surface);
    if (!grid.surface)
        return NULL;
    grid.ground = grid.surface + count;
    grid.away = grid.ground + count;
    grid.falls = grid.away + count;
    for (size_t i = 0; i < count; i++) {
        grid.surface[i] = grid.ground[i] = nowhere;
        grid.away[i] = SHORE_WIDE;
        grid.falls[i] = SHORE_CHURNS;
    }
    for (int ground = 0; ground < 2; ground++) {
        for (uint32_t i = 0; i < land->sheet_count; i++) {
            const LandSheet *sheet = &land->sheets[i];
            const float *const at[3] = { land->corners[sheet->corner[0]].at, land->corners[sheet->corner[1]].at, land->corners[sheet->corner[2]].at };

            /* Pictures with holes are leaves that float on it. */
            if (ground ? !sheet->blended && land->masks[sheet->picture].water == NO_WATER && !land->masks[sheet->picture].solid : is_water(land, sheet))
                fill(&grid, at, ground);
        }
        if (!ground)
            widen(&grid);
    }
    add_lines(&grid, land);
    shore = SDL_calloc(1, sizeof *shore);
    if (shore && !(shore->texels = SDL_malloc(count * sizeof *shore->texels))) {
        SDL_free(shore);
        shore = NULL;
    }
    if (shore) {
        shore->width = (uint32_t)grid.width;
        shore->height = (uint32_t)grid.height;
        shore->x = grid.x;
        shore->z = grid.z;
        shore->texel = grid.texel;
        for (size_t i = 0; i < count; i++) {
            const float depth = grid.surface[i] == nowhere || grid.ground[i] == nowhere ? SHORE_DEEP : grid.surface[i] - grid.ground[i];
            const uint8_t texel[4] = { byte(depth / SHORE_SHALLOW), byte(depth / SHORE_DEEP), byte(grid.away[i] / SHORE_WIDE), byte(grid.falls[i] / SHORE_CHURNS) };

            memcpy(shore->texels[i], texel, sizeof texel);
        }
    }
    SDL_free(grid.surface);
    return shore;
}

void shore_free(Shore *shore)
{
    if (!shore)
        return;
    SDL_free(shore->texels);
    SDL_free(shore);
}
