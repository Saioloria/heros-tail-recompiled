#include "bounce.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL_stdinc.h>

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

struct Bounce { Sources sources; uint32_t buckets[BUCKETS]; uint8_t (*paint)[4]; };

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

static void paint(Bounce *bounce, const Land *land)
{
    static const float most = 150;

    for (uint32_t i = 0; i < land->corner_count; i++) {
        const LandCorner *corner = &land->corners[i];
        float sum[3] = { 0 }, from[3] = { 0 }, high;

        if (corner->glows)
            continue;
        receive(bounce, corner->at, corner->normal, sum, from);
        high = SDL_max(sum[0], SDL_max(sum[1], sum[2]));
        for (int k = 0; k < 3 && high > 0; k++)
            bounce->paint[i][k] = (uint8_t)lroundf(sum[k] / high * most * (1 - expf(-high * 128 / most)));
    }
}

Bounce *bounce_make(const Land *land)
{
    Bounce *bounce = land->glow_count ? SDL_calloc(1, sizeof *bounce) : NULL;
    float area = 0;

    if (!bounce)
        return NULL;
    bounce->paint = SDL_calloc(land->corner_count, sizeof *bounce->paint);
    for (uint32_t i = 0; i < land->glow_count; i++)
        cut(&bounce->sources, land->glows[i].at[0], land->glows[i].at[1], land->glows[i].at[2], land->glows[i].color, 0);
    if (!bounce->paint || !bounce->sources.count) {
        bounce_free(bounce);
        return NULL;
    }
    for (uint32_t i = 0; i < BUCKETS; i++)
        bounce->buckets[i] = NOBODY;
    for (uint32_t i = 0; i < bounce->sources.count; i++) {
        Source *source = &bounce->sources.list[i];
        uint32_t *bucket = &bounce->buckets[bucket_of((int)floorf(source->at[0] / column), (int)floorf(source->at[2] / column))];

        area += source->area;
        source->next = *bucket;
        *bucket = i;
    }
    paint(bounce, land);
    if (getenv("HT_LIGHTS"))
        fprintf(stderr, "[LIGHT] 0x%08X: %.0f square units of lava in %u pieces\n", land->level, (double)area, bounce->sources.count);
    return bounce;
}

void bounce_free(Bounce *bounce)
{
    if (!bounce)
        return;
    SDL_free(bounce->sources.list);
    SDL_free(bounce->paint);
    SDL_free(bounce);
}

const uint8_t (*bounce_paint(const Bounce *bounce))[4]
{
    return (const uint8_t (*)[4])bounce->paint;
}

void bounce_at(const Bounce *bounce, const float at[3], float light[3], float from[3])
{
    receive(bounce, at, NULL, light, from);
}
