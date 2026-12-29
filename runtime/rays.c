#include "rays.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL_stdinc.h>

/* A tree of boxes. The second child of a node is at `right`, the first one right behind it; a leaf has `count` triangles. */
typedef struct { float low[3], high[3]; uint32_t right, count; } Node;
typedef struct { float a[3], ab[3], ac[3], normal[3]; uint32_t of; } Side;
struct Rays { Node *nodes; Side *sides; uint32_t node_count, side_count; };

enum { LEAF = 4 };

static float middle_of(const Side *side, int axis)
{
    return 3 * side->a[axis] + side->ab[axis] + side->ac[axis];
}

/* The half with the smaller middles comes first. */
static void part(Side *sides, uint32_t count, uint32_t half, int axis)
{
    uint32_t low = 0, high = count - 1;

    while (low < high) {
        const float pivot = middle_of(&sides[(low + high) / 2], axis);
        uint32_t i = low, j = high;

        for (;;) {
            Side kept;

            while (middle_of(&sides[i], axis) < pivot)
                i++;
            while (middle_of(&sides[j], axis) > pivot)
                j--;
            if (i >= j)
                break;
            kept = sides[i];
            sides[i++] = sides[j];
            sides[j--] = kept;
        }
        if (half <= j)
            high = j;
        else
            low = j + 1;
    }
}

static void build(Rays *rays, uint32_t first, uint32_t count)
{
    Node *node = &rays->nodes[rays->node_count++];
    int widest = 0;

    for (int k = 0; k < 3; k++) {
        node->low[k] = 1e9f;
        node->high[k] = -1e9f;
    }
    for (uint32_t i = first; i < first + count; i++)
        for (int k = 0; k < 3; k++) {
            const Side *side = &rays->sides[i];
            const float a = side->a[k], b = a + side->ab[k], c = a + side->ac[k];

            node->low[k] = SDL_min(node->low[k], SDL_min(a, SDL_min(b, c)));
            node->high[k] = SDL_max(node->high[k], SDL_max(a, SDL_max(b, c)));
        }
    node->right = first;
    node->count = count;
    if (count <= LEAF)
        return;
    for (int k = 1; k < 3; k++)
        if (node->high[k] - node->low[k] > node->high[widest] - node->low[widest])
            widest = k;
    part(rays->sides + first, count, count / 2, widest);
    node->count = 0;
    build(rays, first, count / 2);
    node->right = rays->node_count;
    build(rays, first + count / 2, count - count / 2);
}

Rays *rays_make(const Land *land)
{
    Rays *rays = SDL_calloc(1, sizeof *rays);

    if (!rays)
        return NULL;
    rays->sides = SDL_malloc(SDL_max(land->triangle_count, 1u) * sizeof *rays->sides);
    rays->nodes = SDL_malloc(2ull * SDL_max(land->triangle_count, 1u) * sizeof *rays->nodes);
    for (uint32_t i = 0; rays->sides && i < land->triangle_count; i++) {
        const LandTriangle *triangle = &land->triangles[i];
        Side side = { .of = i };
        float size = 0, facing = 0;

        for (int k = 0; k < 3; k++) {
            side.a[k] = triangle->at[0][k];
            side.ab[k] = triangle->at[1][k] - side.a[k];
            side.ac[k] = triangle->at[2][k] - side.a[k];
        }
        for (int k = 0; k < 3; k++) {
            side.normal[k] = side.ab[(k + 1) % 3] * side.ac[(k + 2) % 3] - side.ab[(k + 2) % 3] * side.ac[(k + 1) % 3];
            size += side.normal[k] * side.normal[k];
            facing += side.normal[k] * triangle->outside[k];
        }
        if (triangle->mask || size < 1e-8f)
            continue;
        for (int k = 0; k < 3; k++)
            side.normal[k] *= (facing < 0 ? -1.0f : 1.0f) / sqrtf(size);
        rays->sides[rays->side_count++] = side;
    }
    if (!rays->sides || !rays->nodes || !rays->side_count) {
        rays_free(rays);
        return NULL;
    }
    build(rays, 0, rays->side_count);
    return rays;
}

void rays_free(Rays *rays)
{
    if (!rays)
        return;
    SDL_free(rays->nodes);
    SDL_free(rays->sides);
    SDL_free(rays);
}

static bool enters(const Node *node, const float from[3], const float over[3], float reach)
{
    float first = 0, last = reach;

    for (int k = 0; k < 3; k++) {
        const float a = (node->low[k] - from[k]) * over[k], b = (node->high[k] - from[k]) * over[k];

        first = SDL_max(first, SDL_min(a, b));
        last = SDL_min(last, SDL_max(a, b));
    }
    return first <= last;
}

static float dot(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void cross(float out[3], const float a[3], const float b[3])
{
    for (int k = 0; k < 3; k++)
        out[k] = a[(k + 1) % 3] * b[(k + 2) % 3] - a[(k + 2) % 3] * b[(k + 1) % 3];
}

static float meet(const Side *side, const float from[3], const float along[3])
{
    float p[3], q[3], to[3], size, u, v;

    cross(p, along, side->ac);
    size = dot(side->ab, p);
    if (fabsf(size) < 1e-9f)
        return -1;
    for (int k = 0; k < 3; k++)
        to[k] = from[k] - side->a[k];
    u = dot(to, p) / size;
    if (u < 0 || u > 1)
        return -1;
    cross(q, to, side->ab);
    v = dot(along, q) / size;
    return v < 0 || u + v > 1 ? -1 : dot(side->ac, q) / size;
}

bool rays_meet(const Rays *rays, const float from[3], const float along[3], float reach, RayHit *hit)
{
    enum { DEEPEST = 64 };
    uint32_t waiting[DEEPEST], count = 0;
    float over[3];

    hit->distance = reach;
    hit->triangle = 0xFFFFFFFF;
    for (int k = 0; k < 3; k++)
        over[k] = 1 / (fabsf(along[k]) > 1e-7f ? along[k] : 1e-7f);
    waiting[count++] = 0;
    while (count) {
        const uint32_t at = waiting[--count];
        const Node *node = &rays->nodes[at];

        if (!enters(node, from, over, hit->distance))
            continue;
        if (!node->count && count + 2 <= DEEPEST) {
            waiting[count++] = node->right;
            waiting[count++] = at + 1;
        }
        for (uint32_t i = node->right; i < node->right + node->count; i++) {
            const float far = meet(&rays->sides[i], from, along);

            if (far <= 0 || far >= hit->distance)
                continue;
            hit->distance = far;
            hit->triangle = rays->sides[i].of;
            hit->from_behind = dot(rays->sides[i].normal, along) > 0;
        }
    }
    return hit->triangle != 0xFFFFFFFF;
}
