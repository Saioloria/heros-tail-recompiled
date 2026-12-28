#include "model_shape.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL_stdinc.h>

#include "letters.h"

void outline_begin(Outline *outline)
{
    outline->loops = 0;
    outline->start[0] = 0;
}

void outline_loop(Outline *outline, const ShapePoint *points, int count, uint32_t color)
{
    int at = outline->start[outline->loops];

    if (outline->loops == OUTLINE_LOOPS || at + count > OUTLINE_POINTS)
        return;
    for (int i = 0; i < count; i++) {
        const ShapePoint *before = &points[(i + count - 1) % count];

        /* The same place twice has no direction. */
        if (hypotf(points[i].x - before->x, points[i].y - before->y) > 1e-4f)
            outline->at[at++] = points[i];
    }
    if (at - outline->start[outline->loops] < 3)
        return;
    outline->color[outline->loops++] = color;
    outline->start[outline->loops] = at;
}

void outline_round(Outline *outline, float x, float y, float w, float h, float round, int steps, uint32_t color)
{
    ShapePoint points[64];
    int count = 0;

    for (int corner = 0; corner < 4; corner++)
        for (int i = 0; i <= steps && count < (int)SDL_arraysize(points); i++) {
            const float angle = ((float)corner + (float)i / (float)SDL_max(steps, 1)) * SDL_PI_F / 2;
            const float side_x = corner == 0 || corner == 3 ? 1.0f : -1.0f, side_y = corner < 2 ? 1.0f : -1.0f;

            points[count++] = (ShapePoint){ x + side_x * (w / 2 - round) + round * cosf(angle), y + side_y * (h / 2 - round) + round * sinf(angle) };
        }
    outline_loop(outline, points, count, color);
}

int shape_cut(ShapePoint *points, int count, float x, float y, float right_x, float right_y)
{
    ShapePoint out[64];
    int kept = 0;

    for (int i = 0; i < count && kept + 2 < (int)SDL_arraysize(out); i++) {
        const ShapePoint a = points[i], b = points[(i + 1) % count];
        const float da = (a.x - x) * right_x + (a.y - y) * right_y, db = (b.x - x) * right_x + (b.y - y) * right_y;

        if (da >= 0)
            out[kept++] = a;
        if ((da >= 0) != (db >= 0)) {
            const float t = da / (da - db);

            out[kept++] = (ShapePoint){ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
        }
    }
    memcpy(points, out, sizeof *out * (size_t)kept);
    return kept;
}

static float turn(ShapePoint a, ShapePoint b, ShapePoint c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

void outline_curve(Outline *outline, const stbtt_vertex *line, int count, float size, float x, float y, uint32_t color)
{
    enum { STEPS = 2 };
    ShapePoint points[256];
    int used = 0;

    for (int i = 0; i < count; i++) {
        for (int k = 1; line[i].type == STBTT_vcurve && k < STEPS && used && used < (int)SDL_arraysize(points); k++) {
            const float t = (float)k / STEPS, s = 1 - t;

            points[used++] = (ShapePoint){ x + size * (s * s * (float)line[i - 1].x + 2 * s * t * (float)line[i].cx + t * t * (float)line[i].x),
                                           y + size * (s * s * (float)line[i - 1].y + 2 * s * t * (float)line[i].cy + t * t * (float)line[i].y) };
        }
        if (used < (int)SDL_arraysize(points))
            points[used++] = (ShapePoint){ x + size * (float)line[i].x, y + size * (float)line[i].y };
    }
    outline_loop(outline, points, used, color);
}

/* A letter at x of the word, everything in the font's units. */
static void letter(Outline *outline, int glyph, float x, uint32_t color)
{
    const stbtt_fontinfo *font = letters_font();
    stbtt_vertex *line;
    const int count = stbtt_GetGlyphShape(font, glyph, &line);

    for (int begin = 0, end; begin < count; begin = end) {
        for (end = begin + 1; end < count && line[end].type != STBTT_vmove; end++)
            ;
        outline_curve(outline, &line[begin], end - begin, 1, x, 0, color);
    }
    stbtt_FreeShape(font, line);
}

/* Marks the points between two others that the line needs to stay as close as `near`. */
static void needed(const ShapePoint *points, int count, int from, int to, float near, bool *keep)
{
    const ShapePoint a = points[from % count], b = points[to % count];
    const float along = hypotf(b.x - a.x, b.y - a.y);
    float farthest = near;
    int found = -1;

    for (int i = from + 1; i < to; i++) {
        const ShapePoint p = points[i % count];
        const float far = along > 1e-6f ? fabsf(turn(a, b, p)) / along : hypotf(p.x - a.x, p.y - a.y);

        if (far > farthest) {
            farthest = far;
            found = i;
        }
    }
    if (found < 0)
        return;
    keep[found % count] = true;
    needed(points, count, from, found, near, keep);
    needed(points, count, found, to, near, keep);
}

/* The font's lines are drawn by hand, with far more points than a small model shows. */
void outline_simplify(Outline *outline, int first_loop, float near_enough)
{
    static bool keep[OUTLINE_POINTS];
    int out = outline->start[first_loop], next = out;

    for (int i = first_loop; i < outline->loops; i++) {
        const ShapePoint *points = &outline->at[next];
        const int count = outline->start[i + 1] - next, begins = out;
        int left = 0, far = 0;

        for (int k = 0; k < count; k++)
            left = points[k].x + points[k].y < points[left].x + points[left].y ? k : left;
        for (int k = 0; k < count; k++)
            far = hypotf(points[k].x - points[left].x, points[k].y - points[left].y) > hypotf(points[far].x - points[left].x, points[far].y - points[left].y) ? k : far;
        far += far < left ? count : 0;
        memset(keep, 0, sizeof keep);
        keep[left] = keep[far % count] = true;
        needed(points, count, left, far, near_enough, keep);
        needed(points, count, far, left + count, near_enough, keep);
        for (int k = 0; k < count; k++)
            if (keep[k])
                outline->at[out++] = points[k];
        next += count;
        outline->start[i] = begins;
    }
    outline->start[outline->loops] = out;
}

float outline_word(Outline *outline, const char *word, float x, float y, float w, float h, uint32_t color)
{
    const stbtt_fontinfo *font = letters_font();
    const int first_loop = outline->loops, first = outline->start[first_loop];
    float pen = 0, low_x = 1e9f, high_x = -1e9f, low_y = 1e9f, high_y = -1e9f, size;
    int x0, y0, x1, y1, end;

    if (!font || !stbtt_GetCodepointBox(font, 'H', &x0, &y0, &x1, &y1))
        return 0;
    size = h / (float)(y1 - y0);
    for (const char *at = word; *at;) {
        const int glyph = stbtt_FindGlyphIndex(font, (int)SDL_StepUTF8(&at, NULL));
        int wide, unused;

        if (!glyph)
            continue;
        letter(outline, glyph, pen, color);
        stbtt_GetGlyphHMetrics(font, glyph, &wide, &unused);
        pen += (float)wide;
    }
    end = outline->start[outline->loops];
    for (int i = first; i < end; i++) {
        low_x = SDL_min(low_x, outline->at[i].x);
        high_x = SDL_max(high_x, outline->at[i].x);
        low_y = SDL_min(low_y, outline->at[i].y);
        high_y = SDL_max(high_y, outline->at[i].y);
    }
    if (end == first)
        return 0;
    size = SDL_min(size, SDL_min(w / (high_x - low_x), 1.5f * h / (high_y - low_y)));
    for (int i = first; i < end; i++) {
        outline->at[i].x = x + (outline->at[i].x - (low_x + high_x) / 2) * size;
        outline->at[i].y = y + (outline->at[i].y - (low_y + high_y) / 2) * size;
    }
    outline_simplify(outline, first_loop, 0.011f * h);
    return (high_x - low_x) * size;
}

/* ---- from lines to areas ---- */

static float area(const ShapePoint *points, int count)
{
    float sum = 0;

    for (int i = 0; i < count; i++) {
        const ShapePoint a = points[i], b = points[(i + 1) % count];

        sum += a.x * b.y - b.x * a.y;
    }
    return sum / 2;
}

static bool same(ShapePoint a, ShapePoint b)
{
    return fabsf(a.x - b.x) < 1e-6f && fabsf(a.y - b.y) < 1e-6f;
}

static bool within(const ShapePoint *points, int count, ShapePoint p)
{
    bool in = false;

    for (int i = 0; i < count; i++) {
        const ShapePoint a = points[i], b = points[(i + 1) % count];

        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
            in = !in;
    }
    return in;
}

static int depth_of(const Outline *outline, int loop)
{
    int depth = 0;

    for (int i = 0; i < outline->loops; i++)
        depth += i != loop && within(&outline->at[outline->start[i]], outline->start[i + 1] - outline->start[i], outline->at[outline->start[loop]]);
    return depth;
}

/* What is solid lies to the left of every line. */
static void put_in_order(Outline *outline)
{
    for (int i = 0; i < outline->loops; i++) {
        ShapePoint *points = &outline->at[outline->start[i]];
        const int count = outline->start[i + 1] - outline->start[i];

        if ((area(points, count) > 0) == (depth_of(outline, i) % 2 == 0))
            continue;
        for (int k = 0; k < count / 2; k++) {
            const ShapePoint keep = points[k];

            points[k] = points[count - 1 - k];
            points[count - 1 - k] = keep;
        }
    }
}

static bool crosses(ShapePoint a, ShapePoint b, ShapePoint c, ShapePoint d)
{
    if (same(a, c) || same(a, d) || same(b, c) || same(b, d))
        return false;
    return turn(a, b, c) * turn(a, b, d) <= 0 && turn(c, d, a) * turn(c, d, b) <= 0;
}

static bool crosses_any(ShapePoint a, ShapePoint b, const ShapePoint *points, int count)
{
    for (int i = 0; i < count; i++)
        if (crosses(a, b, points[i], points[(i + 1) % count]))
            return true;
    return false;
}

enum { AREA_POINTS = OUTLINE_POINTS * 2 };
typedef struct { ShapePoint at[AREA_POINTS]; int count; } Area;

/* Takes a hole in: a cut leads to it and back. */
static void join(Area *whole, const ShapePoint *hole, int count, const Outline *others)
{
    static ShapePoint out[AREA_POINTS];
    float nearest = 1e9f;
    int from = -1, to = -1, used = 0;

    for (int i = 0; i < whole->count; i++)
        for (int k = 0; k < count; k++) {
            const float far = hypotf(whole->at[i].x - hole[k].x, whole->at[i].y - hole[k].y);
            bool free = far < nearest;

            free = free && !crosses_any(whole->at[i], hole[k], whole->at, whole->count);
            for (int j = 0; free && j < others->loops; j++)
                free = !crosses_any(whole->at[i], hole[k], &others->at[others->start[j]], others->start[j + 1] - others->start[j]);
            if (!free)
                continue;
            nearest = far;
            from = i;
            to = k;
        }
    if (from < 0 || whole->count + count + 2 > AREA_POINTS)
        return;
    for (int i = 0; i <= from; i++)
        out[used++] = whole->at[i];
    for (int k = 0; k <= count; k++)
        out[used++] = hole[(to + k) % count];
    for (int i = from; i < whole->count; i++)
        out[used++] = whole->at[i];
    memcpy(whole->at, out, sizeof *out * (size_t)used);
    whole->count = used;
}

typedef struct { Model *model; float z, turned; } Pen;    /* turned: 1 for the front, -1 for the back */

static int corner(const Pen *pen, float x, float y, float z, const float normal[3], uint32_t color)
{
    Model *model = pen->model;
    ModelCorner *out = &model->corners[model->corner_count];

    if (model->corner_count == MODEL_CORNERS) {
        model->full = true;
        return 0;
    }
    /* The back is the front turned round, so that it can be read from there too. */
    out->place[0] = x * pen->turned;
    out->place[1] = y;
    out->place[2] = z * pen->turned;
    out->normal[0] = normal[0] * pen->turned;
    out->normal[1] = normal[1];
    out->normal[2] = normal[2] * pen->turned;
    out->color = color;
    return model->corner_count++;
}

/* Three or four corners, the first three against the clock seen from outside. */
static void add_strip(Model *model, const int *corners, int count)
{
    int at = model->strip_count;

    if (at + count + 3 > MODEL_STRIP) {
        model->full = true;
        return;
    }
    if (at) {
        model->strip[at] = model->strip[at - 1];
        model->strip[at + 1] = (uint16_t)corners[0];
        at += 2;
        if (at % 2)
            model->strip[at++] = (uint16_t)corners[0];
    }
    for (int i = 0; i < count; i++)
        model->strip[at++] = (uint16_t)corners[i];
    model->strip_count = at;
    model->triangles += count - 2;
}

static bool is_ear(const Area *whole, int before, int here, int after)
{
    const ShapePoint a = whole->at[before], b = whole->at[here], c = whole->at[after];

    if (turn(a, b, c) <= 0)
        return false;
    for (int i = 0; i < whole->count; i++) {
        const ShapePoint p = whole->at[i];

        if (!same(p, a) && !same(p, b) && !same(p, c) && turn(a, b, p) >= 0 && turn(b, c, p) >= 0 && turn(c, a, p) >= 0)
            return false;
    }
    return true;
}

/* Fills an area by cutting off one corner after the other. */
static void fill(const Pen *pen, Area *whole, uint32_t color)
{
    static const float normal[3] = { 0, 0, 1 };
    static int ids[AREA_POINTS];

    for (int i = 0; i < whole->count; i++)
        ids[i] = corner(pen, whole->at[i].x, whole->at[i].y, pen->z, normal, color);
    while (whole->count >= 3) {
        float best = -1;
        int found = -1;

        /* The one with the widest angle first gives fewer splinters. */
        for (int i = 0; i < whole->count; i++) {
            const int before = (i + whole->count - 1) % whole->count, after = (i + 1) % whole->count;
            const ShapePoint a = whole->at[before], b = whole->at[i], c = whole->at[after];
            const float long_side = hypotf(c.x - a.x, c.y - a.y);
            const float good = turn(a, b, c) / SDL_max(long_side * long_side, 1e-9f);

            if (good > best && is_ear(whole, before, i, after)) {
                best = good;
                found = i;
            }
        }
        /* Only what has no area is left without an ear. */
        if (found < 0)
            found = 0;
        else
            add_strip(pen->model, (const int[3]){ ids[(found + whole->count - 1) % whole->count], ids[found], ids[(found + 1) % whole->count] }, 3);
        whole->count--;
        memmove(&whole->at[found], &whole->at[found + 1], sizeof *whole->at * (size_t)(whole->count - found));
        memmove(&ids[found], &ids[found + 1], sizeof *ids * (size_t)(whole->count - found));
    }
}

/* The solid parts of `outline`, without those of `without`. */
static void fill_outline(const Pen *pen, const Outline *outline, const Outline *without, uint32_t color, bool own_color)
{
    static Area whole;

    for (int i = 0; i < outline->loops; i++) {
        const ShapePoint *points = &outline->at[outline->start[i]];

        if (depth_of(outline, i) % 2)
            continue;
        whole.count = outline->start[i + 1] - outline->start[i];
        memcpy(whole.at, points, sizeof *points * (size_t)whole.count);
        for (int pass = 0; pass < 2; pass++) {
            const Outline *holes = pass ? without : outline;

            for (int k = 0; holes && k < holes->loops; k++) {
                const ShapePoint *hole = &holes->at[holes->start[k]];
                const int count = holes->start[k + 1] - holes->start[k];
                ShapePoint turned[OUTLINE_POINTS];

                if ((!pass && k == i) || !within(points, outline->start[i + 1] - outline->start[i], hole[0])
                    || depth_of(holes, k) != (pass ? 0 : depth_of(outline, i) + 1))
                    continue;
                /* It has to run the other way round. */
                for (int j = 0; j < count; j++)
                    turned[j] = area(hole, count) > 0 ? hole[count - 1 - j] : hole[j];
                join(&whole, turned, count, holes);
            }
        }
        fill(pen, &whole, own_color ? outline->color[i] : color);
    }
    /* What is left standing inside of a carved letter. */
    for (int k = 0; without && k < without->loops; k++) {
        const int count = without->start[k + 1] - without->start[k];

        if (depth_of(without, k) % 2 == 0)
            continue;
        whole.count = count;
        for (int j = 0; j < count; j++)
            whole.at[j] = without->at[without->start[k + 1] - 1 - j];
        fill(pen, &whole, color);
    }
}

/* Walls along the lines, from one height to another and moved inwards by `in` there. */
static void add_walls(const Pen *pen, const Outline *outline, float low, float high, float in, bool faces_in, uint32_t color)
{
    for (int i = 0; i < outline->loops; i++) {
        const ShapePoint *points = &outline->at[outline->start[i]];
        const int count = outline->start[i + 1] - outline->start[i];

        for (int k = 0; k < count; k++) {
            const ShapePoint a = points[k], b = points[(k + 1) % count];
            const float long_side = hypotf(b.x - a.x, b.y - a.y), side = faces_in ? -1.0f : 1.0f;
            const float flat = hypotf(high - low, in), up = in / flat, out = (high - low) / flat;
            const float normal[3] = { side * (b.y - a.y) / long_side * out, side * (a.x - b.x) / long_side * out, up };
            ShapePoint top[2] = { a, b };
            int ids[4];

            for (int end = 0; in > 0 && end < 2; end++) {
                const ShapePoint before = points[(k + end + count - 1) % count], here = points[(k + end) % count], after = points[(k + end + 1) % count];
                const float ax = here.x - before.x, ay = here.y - before.y, bx = after.x - here.x, by = after.y - here.y;
                const float al = hypotf(ax, ay), bl = hypotf(bx, by);
                const float nx = -ay / al - by / bl, ny = ax / al + bx / bl, whole = nx * nx + ny * ny;

                top[end].x += nx * 2 * in / SDL_max(whole, 0.5f);
                top[end].y += ny * 2 * in / SDL_max(whole, 0.5f);
            }
            ids[0] = corner(pen, a.x, a.y, low, normal, color);
            ids[1] = corner(pen, b.x, b.y, low, normal, color);
            ids[2] = corner(pen, top[0].x, top[0].y, high, normal, color);
            ids[3] = corner(pen, top[1].x, top[1].y, high, normal, color);
            if (faces_in)
                add_strip(pen->model, (const int[4]){ ids[1], ids[0], ids[3], ids[2] }, 4);
            else
                add_strip(pen->model, ids, 4);
        }
    }
}

static void move_in(Outline *outline, float in)
{
    static ShapePoint out[OUTLINE_POINTS];

    for (int i = 0; i < outline->loops; i++) {
        const ShapePoint *points = &outline->at[outline->start[i]];
        const int count = outline->start[i + 1] - outline->start[i];

        for (int k = 0; k < count; k++) {
            const ShapePoint before = points[(k + count - 1) % count], here = points[k], after = points[(k + 1) % count];
            const float ax = here.x - before.x, ay = here.y - before.y, bx = after.x - here.x, by = after.y - here.y;
            const float al = hypotf(ax, ay), bl = hypotf(bx, by);
            const float nx = -ay / al - by / bl, ny = ax / al + bx / bl, whole = nx * nx + ny * ny;

            out[outline->start[i] + k] = (ShapePoint){ here.x + nx * 2 * in / SDL_max(whole, 0.5f), here.y + ny * 2 * in / SDL_max(whole, 0.5f) };
        }
    }
    memcpy(outline->at, out, sizeof *out * (size_t)outline->start[outline->loops]);
}

/* The back is turned round: there the body has to be mirrored to meet its rim. What is carved stays readable and only goes
 * to the mirrored place. */
static void turn_round(Outline *body, Outline *carved)
{
    float low = 1e9f, high = -1e9f;

    for (int i = 0; i < body->start[body->loops]; i++)
        body->at[i].x = -body->at[i].x;
    for (int i = 0; i < carved->start[carved->loops]; i++) {
        low = SDL_min(low, carved->at[i].x);
        high = SDL_max(high, carved->at[i].x);
    }
    for (int i = 0; i < carved->start[carved->loops]; i++)
        carved->at[i].x -= low + high;
}

void shape_build(const Shape *shape, Model *model)
{
    static Outline body, top, carved;
    const float broken = shape->bevel > 0 ? shape->half - shape->bevel : shape->half;

    model->corner_count = model->strip_count = model->triangles = 0;
    model->full = false;
    body = shape->body;
    carved = shape->carved;
    for (int back = 0; back < 2; back++) {
        const float turned = back ? -1.0f : 1.0f;
        const Pen face = { model, shape->half, turned }, ground = { model, shape->half - shape->depth, turned };

        if (back)
            turn_round(&body, &carved);
        put_in_order(&body);
        put_in_order(&carved);
        top = body;
        if (shape->bevel > 0)
            move_in(&top, shape->bevel);
        fill_outline(&face, &top, &carved, shape->colors.face, false);
        fill_outline(&ground, &carved, NULL, 0, true);
        add_walls(&face, &carved, shape->half - shape->depth, shape->half, 0, true, shape->colors.wall);
        if (shape->bevel > 0)
            add_walls(&face, &body, broken, shape->half, shape->bevel, false, shape->colors.bevel);
        /* The rim, from the middle on, is the same all round. */
        if (!back)
            add_walls(&face, &body, -broken, broken, 0, false, shape->colors.side);
    }
}
