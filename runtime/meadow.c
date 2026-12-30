#include "meadow.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_thread.h>

#include "rays.h"

/* The grounds that are meadows, by their number in texture packs, the same on both discs (docs/game-notes/graphics.md). */
static const uint32_t meadows[] = { 0x34179A01, 0xBCB2C543, 0xC5B3A2D6, 0xC33B5372, 0xB9126184, 0xCFA19ECE, 0x175C06B8, 0xFEC7F8C0, 0x90305C1A };
/* Only shades what lies below. */
enum { SHADE = 0x31667B74 };

enum { FLOORS_HERE = 5, BIN = 4, PART = 8, NODES = 2 /* to a unit */, AROUND = 3 /* nodes */ };

/* `normal` is that of the surface, `looks` the one of its corners, by which the land is lit. A `decal` is flowers or a shadow, with nothing
 * of the ground at its own height. `heals` is a corner with a second colour, and 1, or 0. */
typedef struct { float y, color[3], healed[3], meadow, paint, healed_paint, sky, normal[3], looks[3]; uint32_t heals; bool decal; } Floor;
typedef struct { float y[FLOORS_HERE], meadow[FLOORS_HERE]; int count; } Node;
typedef struct { MeadowPoint *points; uint32_t count, room; uint16_t heals[MEADOW_HEALS]; int heal_count; } Found;

typedef struct {
    const Land *land;
    const SunMap *map;
    const uint8_t (*seen)[4];
    Rays *rays;
    float x, z, per_unit;               /* the corner of the area */
    int wide, deep;                     /* in units, whole parts */
    uint32_t *bin_first, *bin_sheets;
    uint8_t *kind;                      /* of each picture: 1 for a meadow, 2 for shade */
    Node *nodes;
    float (*soft)[FLOORS_HERE];         /* how far in the meadow each floor of a node is */
    Found *found;                       /* for each part */
} Work;

/* ---- on several threads ---- */

typedef struct { void (*job)(Work *work, int number); Work *work; int count; SDL_AtomicInt next; } Jobs;

static int SDLCALL help(void *data)
{
    Jobs *jobs = data;

    for (int i; (i = SDL_AddAtomicInt(&jobs->next, 1)) < jobs->count;)
        jobs->job(jobs->work, i);
    return 0;
}

static void run(Work *work, void (*job)(Work *work, int number), int count)
{
    enum { MOST_HELPERS = 5 };
    Jobs jobs = { job, work, count, { 0 } };
    SDL_Thread *helpers[MOST_HELPERS] = { 0 };

    for (int i = 0; i < SDL_clamp(SDL_GetNumLogicalCPUCores() / 2 - 1, 0, MOST_HELPERS); i++)
        helpers[i] = SDL_CreateThread(help, "meadow", &jobs);
    help(&jobs);
    for (int i = 0; i < MOST_HELPERS; i++)
        SDL_WaitThread(helpers[i], NULL);
}

/* ---- the ground ---- */

static uint32_t mix_bits(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;

    h = (h ^ h >> 15) * 0x2C1B3C6Du;
    h = (h ^ h >> 12) * 0x297A2D39u;
    return h ^ h >> 15;
}

static float chance(uint32_t a, uint32_t b, uint32_t c)
{
    return (float)(mix_bits(a, b, c) >> 8) / 16777216.0f;
}

static void look_up(const LandMask *mask, float u, float v, float out[4])
{
    const float x = (u - floorf(u)) * (float)mask->small_width - 0.5f, y = (v - floorf(v)) * (float)mask->small_height - 0.5f;
    const float fx = x - floorf(x), fy = y - floorf(y);
    const uint32_t wide = mask->small_width, high = mask->small_height;

    memset(out, 0, 4 * sizeof *out);
    for (int i = 0; i < 4; i++) {
        const uint32_t column = ((uint32_t)((int)floorf(x) + (i & 1)) + wide) % wide, row = ((uint32_t)((int)floorf(y) + (i >> 1)) + high) % high;
        const uint32_t texel = mask->small[row * wide + column];
        const float weight = (i & 1 ? fx : 1 - fx) * (i >> 1 ? fy : 1 - fy) / 255.0f;

        for (int k = 0; k < 4; k++)
            out[k] += weight * (float)(texel >> (k == 3 ? 24 : 16 - 8 * k) & 0xFF);
    }
}

/* One unit long, and up. */
static void upright(float normal[3])
{
    const float size = sqrtf(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]) * (normal[1] < 0 ? -1.0f : 1.0f);

    for (int k = 0; k < 3; k++)
        normal[k] = size != 0 ? normal[k] / size : k == 1;
}

/* One more sheet over a floor, as the game draws it. */
static bool lay(const Work *work, const LandSheet *sheet, const float part[3], Floor *floor, bool first)
{
    const LandCorner *all = work->land->corners;
    const uint8_t kind = work->kind[sheet->picture];
    float look[4], paint[4] = { 0 }, healed[4] = { 0 }, u = 0, v = 0, covers, covers_healed;
    const float hole = 0.59f;

    for (int i = 0; i < 3; i++) {
        const LandCorner *corner = &all[sheet->corner[i]];

        if (corner->healed != corner->color)
            floor->heals = sheet->corner[i] + 1;
        u += part[i] * sheet->on[i][0];
        v += part[i] * sheet->on[i][1];
        for (int k = 0; k < 4; k++) {
            paint[k] += part[i] * (float)(corner->color >> (k == 3 ? 24 : 16 - 8 * k) & 0xFF);
            healed[k] += part[i] * (float)(corner->healed >> (k == 3 ? 24 : 16 - 8 * k) & 0xFF);
        }
    }
    look_up(&work->land->masks[sheet->picture], u, v, look);
    covers = first || !sheet->blended ? 1.0f : look[3] * paint[3] / 255.0f;
    covers_healed = first || !sheet->blended ? 1.0f : look[3] * healed[3] / 255.0f;
    if (!sheet->blended && look[3] < hole)
        return false;
    if (first)
        floor->decal = sheet->blended;
    for (int k = 0; k < 3; k++) {
        floor->color[k] += (SDL_min(look[k] * paint[k] / 128.0f, 1.0f) - floor->color[k]) * covers;
        floor->healed[k] += (SDL_min(look[k] * healed[k] / 128.0f, 1.0f) - floor->healed[k]) * covers_healed;
    }
    if (kind != 2) {
        floor->meadow += ((kind == 1) - floor->meadow) * covers;
        floor->paint += ((0.3f * paint[0] + 0.59f * paint[1] + 0.11f * paint[2]) - floor->paint) * covers;
        floor->healed_paint += ((0.3f * healed[0] + 0.59f * healed[1] + 0.11f * healed[2]) - floor->healed_paint) * covers_healed;
    }
    if (!first)
        return true;
    floor->sky = 0;
    memset(floor->looks, 0, sizeof floor->looks);
    for (int i = 0; i < 3; i++) {
        floor->sky += part[i] * (float)work->seen[sheet->corner[i]][3];
        for (int k = 0; k < 3; k++)
            floor->looks[k] += part[i] * all[sheet->corner[i]].normal[k];
    }
    for (int k = 0; k < 3; k++) {
        const float *a = all[sheet->corner[0]].at, *b = all[sheet->corner[1]].at, *c = all[sheet->corner[2]].at;
        const int m = (k + 1) % 3, n = (k + 2) % 3;

        floor->normal[k] = (b[m] - a[m]) * (c[n] - a[n]) - (b[n] - a[n]) * (c[m] - a[m]);
    }
    upright(floor->normal);
    upright(floor->looks);
    return true;
}

/* Every floor over a place, with all of its sheets. A carpet lies only 0.03 above the ground and is one of its own. */
static int floors_at(const Work *work, float x, float z, Floor out[FLOORS_HERE])
{
    const float same = 0.012f;
    const int across = (int)floorf((x - work->x) / BIN), down = (int)floorf((z - work->z) / BIN);
    int count = 0;

    if (across < 0 || down < 0 || across >= work->wide / BIN || down >= work->deep / BIN)
        return 0;
    for (uint32_t i = work->bin_first[down * (work->wide / BIN) + across]; i < work->bin_first[down * (work->wide / BIN) + across + 1]; i++) {
        const LandSheet *sheet = &work->land->sheets[work->bin_sheets[i]];
        const float *a = work->land->corners[sheet->corner[0]].at, *b = work->land->corners[sheet->corner[1]].at, *c = work->land->corners[sheet->corner[2]].at;
        const float area = (b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2]);
        float part[3], y;
        int at = 0;

        part[1] = ((x - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (z - a[2])) / area;
        part[2] = ((b[0] - a[0]) * (z - a[2]) - (x - a[0]) * (b[2] - a[2])) / area;
        part[0] = 1 - part[1] - part[2];
        if (!(part[0] >= -1e-4f && part[1] >= -1e-4f && part[2] >= -1e-4f))
            continue;
        y = part[0] * a[1] + part[1] * b[1] + part[2] * c[1];
        while (at < count && fabsf(out[at].y - y) > same)
            at++;
        if (at == FLOORS_HERE)
            continue;
        if (at == count) {
            memset(&out[at], 0, sizeof out[at]);
            out[at].y = y;
            count += lay(work, sheet, part, &out[at], true);
        } else {
            lay(work, sheet, part, &out[at], false);
        }
    }
    return count;
}

static bool is_back(const Work *work, const RayHit *hit, const float along[3])
{
    const LandTriangle *triangle = &work->land->triangles[hit->triangle];
    float sum = 0;

    for (int k = 0; k < 3; k++) {
        const float *a = triangle->at[0], *b = triangle->at[1], *c = triangle->at[2];
        const int m = (k + 1) % 3, n = (k + 2) % 3;

        sum += along[k] * ((b[m] - a[m]) * (c[n] - a[n]) - (b[n] - a[n]) * (c[m] - a[m]));
    }
    return triangle->turned ? sum < 0 : sum > 0;
}

/* Nothing grows below a path or in a rock: the one lies close above the ground, the other is seen from inside to all sides. The crown of a tree
 * is seen from inside too, but only above. */
static bool is_covered(const Work *work, float x, float y, float z)
{
    static const float sides[4][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
    const float from[3] = { x, y + 0.012f, z }, higher[3] = { x, y + 0.25f, z }, up[3] = { 0, 1, 0 }, close = 0.7f, highest = 40;
    RayHit hit;
    int inside = 0;

    if (!work->rays || !rays_meet(work->rays, from, up, highest, &hit))
        return false;
    if (hit.distance < close || !is_back(work, &hit, up))
        return hit.distance < close;
    for (int i = 0; i < 4; i++)
        inside += rays_meet(work->rays, higher, sides[i], highest, &hit) && is_back(work, &hit, sides[i]);
    return inside > 2;
}

/* What lies flat on the ground has pictures with holes, which no ray sees: nothing grows below carpets and slabs, and little
 * where paths and flowers are blended over it. */
static float beside(const Floor *floors, int count, int of)
{
    const float highest = 0.7f, lowest = 0.3f, dark = 0.12f;
    float leaves = 1;

    for (int i = 0; i < count; i++) {
        const float above = floors[i].y - floors[of].y;

        if (above <= 0 || above > highest)
            continue;
        if (!floors[i].decal)
            return 0;
        if (SDL_max(floors[i].color[0], floors[i].color[1]) > dark)
            leaves = lowest;
    }
    return leaves;
}

static void node_job(Work *work, int row)
{
    const int wide = work->wide * NODES;

    for (int column = 0; column < wide; column++) {
        const float x = work->x + ((float)column + 0.5f) / NODES, z = work->z + ((float)row + 0.5f) / NODES;
        Node *node = &work->nodes[row * wide + column];
        Floor floors[FLOORS_HERE];
        const int count = floors_at(work, x, z, floors);

        for (int i = 0; i < count; i++) {
            const float much = floors[i].meadow * SDL_clamp((floors[i].normal[1] - 0.55f) / 0.2f, 0.0f, 1.0f) * beside(floors, count, i);

            if (floors[i].decal)
                continue;

            node->y[node->count] = floors[i].y;
            node->meadow[node->count++] = much < 0.02f || is_covered(work, x, floors[i].y, z) ? 0 : much;
        }
    }
}

/* The floor of a node that goes on from one at this height, -1 for none. */
static int same_floor(const Node *node, float y, float away)
{
    int best = -1;
    float least = 0.15f + 0.75f * away;

    for (int i = 0; i < node->count; i++)
        if (fabsf(node->y[i] - y) < least) {
            least = fabsf(node->y[i] - y);
            best = i;
        }
    return best;
}

/* Half of what is around an edge is no meadow, so there it is 0 and the grass begins inside. Where the ground itself ends, as at a ledge or a
 * wall, it goes on until there. */
static void soften_job(Work *work, int row)
{
    const int wide = work->wide * NODES, deep = work->deep * NODES;

    for (int column = 0; column < wide; column++) {
        const Node *node = &work->nodes[row * wide + column];

        for (int i = 0; i < node->count; i++) {
            float sum = 0, all = 0;

            if (node->meadow[i] <= 0)
                continue;

            for (int dz = -AROUND; dz <= AROUND; dz++)
                for (int dx = -AROUND; dx <= AROUND; dx++) {
                    const float away = sqrtf((float)(dx * dx + dz * dz)), weight = SDL_max(1 - away / (AROUND + 0.5f), 0.0f);
                    const int x = column + dx, z = row + dz;
                    int other;

                    if (weight <= 0 || x < 0 || z < 0 || x >= wide || z >= deep)
                        continue;
                    other = same_floor(&work->nodes[z * wide + x], node->y[i], away / NODES);
                    if (other < 0)
                        continue;
                    all += weight;
                    sum += weight * work->nodes[z * wide + x].meadow[other];
                }
            work->soft[row * wide + column][i] = SDL_clamp(2.2f * sum / all - 1.1f, 0.0f, 1.0f);
        }
    }
}

/* Between four nodes. */
static float much_at(const Work *work, float x, float y, float z)
{
    const int wide = work->wide * NODES, deep = work->deep * NODES;
    const float across = (x - work->x) * NODES - 0.5f, down = (z - work->z) * NODES - 0.5f;
    const float fx = across - floorf(across), fz = down - floorf(down);
    float sum = 0, all = 0;

    for (int i = 0; i < 4; i++) {
        const int column = (int)floorf(across) + (i & 1), row = (int)floorf(down) + (i >> 1);
        const float weight = (i & 1 ? fx : 1 - fx) * (i >> 1 ? fz : 1 - fz);
        int floor;

        if (column < 0 || row < 0 || column >= wide || row >= deep || (floor = same_floor(&work->nodes[row * wide + column], y, 0.5f)) < 0)
            continue;
        sum += work->soft[row * wide + column][floor] * weight;
        all += weight;
    }
    return all > 0.01f ? sum / all : 0;
}

static float smooth(float low, float high, float x)
{
    const float t = SDL_clamp((x - low) / (high - low), 0.0f, 1.0f);

    return t * t * (3 - 2 * t);
}

/* The share of the texels around that nothing nearer to the sun covers, as the shader of the land has it. */
static float sun_at(const Work *work, const float at[3], const float normal[3])
{
    const SunMap *map = work->map;
    const float facing = normal[0] * map->direction[0] + normal[1] * map->direction[1] + normal[2] * map->direction[2];
    float place[3], lit = 0;
    int count = 0;

    for (int i = 0; i < 3; i++) {
        const float *row = i == 0 ? map->across : i == 1 ? map->down : map->toward;

        place[i] = row[0] * at[0] + row[1] * (at[1] + 0.12f) + row[2] * at[2] + row[3];
    }
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++) {
            const int x = (int)floorf(place[0]) + dx, y = (int)floorf(place[1]) + dy;

            count++;
            lit += x < 0 || y < 0 || x >= (int)map->width || y >= (int)map->height
                   || (float)map->nearness[(uint32_t)y * map->width + (uint32_t)x] / 65535.0f < place[2] + 1.5f * map->texel / map->span;
        }
    return lit / (float)count * smooth(0, 0.6f, facing);
}

static uint8_t byte(float value)
{
    return (uint8_t)SDL_clamp(value * 255.0f + 0.5f, 0.0f, 255.0f);
}

static MeadowPoint point_of(const Work *work, const Floor *floor, float x, float z, float much, uint32_t seed)
{
    MeadowPoint point = { .at = { x, floor->y, z }, .much = byte(much), .sky = (uint8_t)floor->sky, .open = OPEN_ONE };

    for (int k = 0; k < 3; k++) {
        point.color[k] = byte(floor->color[k]);
        point.healed[k] = byte(floor->healed[k]);
    }
    point.normal[0] = (int8_t)(floor->normal[0] * 127);
    point.normal[1] = (int8_t)(floor->normal[2] * 127);
    point.paint = (uint8_t)SDL_clamp(floor->paint, 0.0f, 255.0f);
    point.healed_paint = (uint8_t)SDL_clamp(floor->healed_paint, 0.0f, 255.0f);
    point.sun = work->map ? byte(sun_at(work, point.at, floor->looks)) : 0;
    point.rank = (uint8_t)(seed >> 8);
    point.turn = (uint8_t)seed;
    return point;
}

static bool keep(Found *found, const MeadowPoint *point)
{
    if (found->count == found->room) {
        MeadowPoint *more = SDL_realloc(found->points, (found->room = found->room ? 2 * found->room : 1024) * sizeof *more);

        if (!more)
            return false;
        found->points = more;
    }
    found->points[found->count++] = *point;
    return true;
}

/* Which mesh of the land a corner belongs to. They come in the order of their corners. */
static uint32_t mesh_of(const Land *land, uint32_t corner)
{
    uint32_t low = 0, high = land->mesh_count;

    while (high - low > 1) {
        const uint32_t middle = (low + high) / 2;

        if (land->meshes[middle].corner <= corner)
            low = middle;
        else
            high = middle;
    }
    return low;
}

static void note_healing(const Land *land, Found *found, uint32_t corner)
{
    const uint32_t mesh = mesh_of(land, corner);

    if (mesh > UINT16_MAX || found->heal_count == MEADOW_HEALS)
        return;
    for (int i = 0; i < found->heal_count; i++)
        if (found->heals[i] == mesh)
            return;
    found->heals[found->heal_count++] = (uint16_t)mesh;
}

static int SDLCALL by_rank(const void *a, const void *b)
{
    return (int)((const MeadowPoint *)a)->rank - (int)((const MeadowPoint *)b)->rank;
}

/* One in each square of a net, somewhere in it: evenly spread, but in no rows. */
static void point_job(Work *work, int number)
{
    const int parts = work->wide / PART, side = (int)ceilf(PART * sqrtf(work->per_unit));
    const float step = (float)PART / (float)side, left = work->x + (float)(number % parts * PART), top = work->z + (float)(number / parts * PART);
    Found *found = &work->found[number];

    for (int i = 0; i < side * side; i++) {
        const uint32_t column = (uint32_t)(number % parts * side + i % side), row = (uint32_t)(number / parts * side + i / side);
        const float x = left + ((float)(i % side) + chance(column, row, 1)) * step, z = top + ((float)(i / side) + chance(column, row, 2)) * step;
        Floor floors[FLOORS_HERE];
        const int count = floors_at(work, x, z, floors);

        for (int k = 0; k < count; k++) {
            const float much = floors[k].meadow > 0.02f && !floors[k].decal ? much_at(work, x, floors[k].y, z) : 0;
            const MeadowPoint point = point_of(work, &floors[k], x, z, much, mix_bits(column, row, 3 + (uint32_t)k));

            if (much <= 0.08f)
                continue;
            if (!keep(found, &point))
                return;
            if (floors[k].heals)
                note_healing(work->land, found, floors[k].heals - 1);
        }
    }
    SDL_qsort(found->points, found->count, sizeof *found->points, by_rank);
}

/* ---- all of it ---- */

static bool sort_into_bins(Work *work)
{
    const int wide = work->wide / BIN, count = wide * (work->deep / BIN);
    uint32_t *next = SDL_malloc(sizeof *next * (size_t)count);

    work->bin_first = SDL_calloc((size_t)count + 1, sizeof *work->bin_first);
    if (!next || !work->bin_first) {
        SDL_free(next);
        return false;
    }
    /* Counted first, then put in. */
    for (int round = 0; round < 2; round++) {
        for (uint32_t i = 0; i < work->land->sheet_count; i++) {
            const LandSheet *sheet = &work->land->sheets[i];
            float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
            int from[2], to[2];

            for (int c = 0; c < 3; c++)
                for (int k = 0; k < 2; k++) {
                    const float at = work->land->corners[sheet->corner[c]].at[2 * k];

                    low[k] = SDL_min(low[k], at);
                    high[k] = SDL_max(high[k], at);
                }
            for (int k = 0; k < 2; k++) {
                const float begin = k ? work->z : work->x;

                from[k] = SDL_max((int)floorf((low[k] - begin) / BIN), 0);
                to[k] = SDL_min((int)floorf((high[k] - begin) / BIN), (k ? work->deep : work->wide) / BIN - 1);
            }
            for (int y = from[1]; y <= to[1]; y++)
                for (int x = from[0]; x <= to[0]; x++) {
                    if (round)
                        work->bin_sheets[next[y * wide + x]++] = i;
                    else
                        work->bin_first[y * wide + x + 1]++;
                }
        }
        if (round)
            break;
        for (int i = 0; i < count; i++)
            work->bin_first[i + 1] += work->bin_first[i];
        memcpy(next, work->bin_first, sizeof *next * (size_t)count);
        work->bin_sheets = SDL_malloc(sizeof *work->bin_sheets * SDL_max(work->bin_first[count], 1u));
        if (!work->bin_sheets)
            break;
    }
    SDL_free(next);
    return work->bin_sheets != NULL;
}

/* False when nothing in the level is a meadow. */
static bool find_area(Work *work)
{
    const Land *land = work->land;
    float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };

    work->kind = SDL_calloc(SDL_max(land->mask_count, 1u), 1);
    if (!work->kind)
        return false;
    for (uint32_t i = 0; i < land->mask_count; i++) {
        for (size_t k = 0; k < SDL_arraysize(meadows); k++)
            work->kind[i] |= land->masks[i].id == meadows[k];
        if (land->masks[i].id == SHADE)
            work->kind[i] = 2;
    }
    for (uint32_t i = 0; i < land->sheet_count; i++)
        for (int c = 0; c < 3 && work->kind[land->sheets[i].picture] == 1; c++)
            for (int k = 0; k < 2; k++) {
                const float at = land->corners[land->sheets[i].corner[c]].at[2 * k];

                low[k] = SDL_min(low[k], at);
                high[k] = SDL_max(high[k], at);
            }
    if (low[0] > high[0])
        return false;
    work->x = floorf(low[0] / PART) * PART;
    work->z = floorf(low[1] / PART) * PART;
    work->wide = (int)(floorf(high[0] / PART) * PART + PART - work->x);
    work->deep = (int)(floorf(high[1] / PART) * PART + PART - work->z);
    return true;
}

static Meadow *collect(Work *work)
{
    const int parts = work->wide / PART * (work->deep / PART);
    Meadow *meadow = SDL_calloc(1, sizeof *meadow);
    uint32_t count = 0;

    if (!meadow || !(meadow->parts = SDL_calloc((size_t)parts, sizeof *meadow->parts))) {
        SDL_free(meadow);
        return NULL;
    }
    for (int i = 0; i < parts; i++) {
        MeadowPart *part = &meadow->parts[i];

        *part = (MeadowPart){ { 1e9f, 1e9f, 1e9f }, { -1e9f, -1e9f, -1e9f }, count, work->found[i].count, { 0 }, work->found[i].heal_count };
        memcpy(part->heals, work->found[i].heals, sizeof part->heals);
        count += part->count;
        for (uint32_t p = 0; p < part->count; p++)
            for (int k = 0; k < 3; k++) {
                part->low[k] = SDL_min(part->low[k], work->found[i].points[p].at[k]);
                part->high[k] = SDL_max(part->high[k], work->found[i].points[p].at[k]);
            }
    }
    meadow->points = SDL_malloc(sizeof *meadow->points * SDL_max(count, 1u));
    for (int i = 0; i < parts && meadow->points; i++)
        if (work->found[i].count)
            memcpy(meadow->points + meadow->parts[i].first, work->found[i].points, sizeof *meadow->points * work->found[i].count);
    meadow->point_count = meadow->points ? count : 0;
    meadow->part_count = (uint32_t)parts;
    return meadow;
}

Meadow *meadow_make(const Land *land, const SunMap *map, const uint8_t (*seen)[4], float per_unit)
{
    Work work = { .land = land, .map = map && map->nearness ? map : NULL, .seen = seen, .per_unit = per_unit };
    Meadow *meadow = NULL;
    size_t nodes;
    int parts = 0;

    if (land->sheet_count && find_area(&work) && sort_into_bins(&work)) {
        nodes = (size_t)(work.wide * NODES) * (size_t)(work.deep * NODES);
        parts = work.wide / PART * (work.deep / PART);
        work.nodes = SDL_calloc(nodes, sizeof *work.nodes);
        work.soft = SDL_calloc(nodes, sizeof *work.soft);
        work.found = SDL_calloc((size_t)parts, sizeof *work.found);
        work.rays = rays_make(land);
        if (work.nodes && work.soft && work.found) {
            run(&work, node_job, work.deep * NODES);
            run(&work, soften_job, work.deep * NODES);
            run(&work, point_job, parts);
            meadow = collect(&work);
        }
    }
    for (int i = 0; i < parts && work.found; i++)
        SDL_free(work.found[i].points);
    rays_free(work.rays);
    SDL_free(work.found);
    SDL_free(work.soft);
    SDL_free(work.nodes);
    SDL_free(work.kind);
    SDL_free(work.bin_first);
    SDL_free(work.bin_sheets);
    return meadow;
}

static uint8_t open_at(const Ground *ground, const float at[3])
{
    const float across = (at[0] - ground->x) / ground->texel - 0.5f, down = (at[2] - ground->z) / ground->texel - 0.5f;
    const float fx = across - floorf(across), fz = down - floorf(down);
    float sum = 0, all = 0;

    for (int i = 0; i < 4; i++) {
        const int x = SDL_clamp((int)floorf(across) + (i & 1), 0, (int)ground->width - 1), z = SDL_clamp((int)floorf(down) + (i >> 1), 0, (int)ground->height - 1);
        const size_t texel = (size_t)z * ground->width + (size_t)x;
        const float weight = (i & 1 ? fx : 1 - fx) * (i >> 1 ? fz : 1 - fz);
        float least = 1.5f;
        int best = -1;

        for (int f = 0; f < FLOORS; f++) {
            const float off = fabsf(ground->low + (float)ground->heights[texel][f] / 65535.0f * ground->span - at[1]);

            if (ground->heights[texel][f] && ground->open[texel][f] && off < least) {
                least = off;
                best = f;
            }
        }
        if (best < 0)
            continue;
        sum += weight * (float)ground->open[texel][best];
        all += weight;
    }
    return all > 0.01f ? (uint8_t)(sum / all + 0.5f) : OPEN_ONE;
}

void meadow_open(Meadow *meadow, const Ground *ground)
{
    for (uint32_t i = 0; ground && i < meadow->point_count; i++)
        meadow->points[i].open = open_at(ground, meadow->points[i].at);
}

void meadow_free(Meadow *meadow)
{
    if (!meadow)
        return;
    SDL_free(meadow->points);
    SDL_free(meadow->parts);
    SDL_free(meadow);
}
